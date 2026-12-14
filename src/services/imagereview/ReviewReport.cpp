#include "ReviewReport.h"
#include "ImageReviewSession.h"
#include "services/label/LabelVisibility.h"
#include "services/project/SessionStateStore.h"
#include <QBitArray>
#include <QDateTime>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QRegularExpression>
#include <QtConcurrentRun>
#include <utility>

namespace labelqt::services {
namespace {
using Service = ImageReviewReportService;
std::optional<QBitArray> parsePages(QString range, int count)
{
    QBitArray pages(count);
    static const QRegularExpression interval(QStringLiteral(R"(^([0-9]+)(?:\s*-\s*([0-9]+))?$)"));
    if (range.size() > 256)
        return {};
    for (const auto& part : range.replace(QChar(0xff0c), ',').split(',')) {
        const auto m = interval.match(part.trimmed());
        const int from = m.captured(1).toInt(), to = m.hasCaptured(2) ? m.captured(2).toInt() : from;
        if (!m.hasMatch() || from < 1 || to < from || to > count)
            return {};
        pages.fill(true, from - 1, to);
    }
    return pages;
}
QString stateText(bool resolved)
{
    return resolved ? QCoreApplication::translate("labelqt::services::ReviewFeedback", "Resolved")
                    : QCoreApplication::translate("labelqt::services::ReviewFeedback", "Open");
}
} // namespace
ReviewReport::ReviewReport(ImageReviewSession& session) : m_session(session)
{
    connect(&session, &ImageReviewSession::mappingChanged, this, &ReviewReport::invalidate);
    connect(&session, &ImageReviewSession::labelSourceChanged, this, &ReviewReport::invalidate);
    connect(&session, &ImageReviewSession::stateChanged, this, [this] {
        if (m_session.loading())
            invalidate();
    });
}
ReviewReport::~ReviewReport()
{
    cancel();
}
void ReviewReport::cancel()
{
    if (m_cancel)
        m_cancel->store(true);
}
void ReviewReport::invalidate()
{
    if (m_data.state.issues.isEmpty())
        return;
    discard();
    emit invalidated();
}
void ReviewReport::discard()
{
    cancel();
    m_cancel.reset();
    m_data = {};
    m_prepared.reset();
    m_content = {};
    m_rows.clear();
    m_selected.clear();
    m_choices.clear();
    m_subjects.clear();
    m_layer = -1;
    m_error.clear();
    emit changed();
}
void ReviewReport::reset()
{
    discard();
    if (m_session.loading())
        return;
    m_data = {m_session.m_a, m_session.m_b, m_session.m_state};
    m_current = m_session.index();
    m_layer = m_session.labelSource();
    m_rows = m_data.state.issueRows();
    filter(0, {}, -1, 3, false, false, preferAnnotated());
}
bool ReviewReport::preferAnnotated() const
{
    return SessionStateStore().annotatedReviewReport();
}
bool ReviewReport::hasLabels() const
{
    return m_layer >= 0 && m_layer < m_data.a.layers.size();
}
void ReviewReport::filter(int scope, const QString& range, int categories, int states, bool overview, bool original,
                          bool annotated)
{
    if (busy())
        return;
    m_error.clear();
    m_subjects.clear();
    m_choices.clear();
    m_prepared.reset();
    m_content = {};
    m_content.original = original;
    m_content.layout = annotated ? ReviewReportLayout::Annotated : ReviewReportLayout::Details;
    m_content.overview = overview && !annotated;
    const auto& state = std::as_const(m_data.state);
    const int count = int(state.rows.size());
    const auto pages = scope == 2 ? parsePages(range, count) : std::optional<QBitArray>{};
    if (scope < 0 || scope > 2 || (scope == 2 && !pages)) {
        m_error = tr("Enter page numbers from 1 to %1, e.g. 1,3-5.").arg(count);
        m_selected.clear();
        emit changed();
        return;
    }
    const auto names = m_session.feedback()->categories();
    QStringList selectedNames, selectedStates;
    for (int i = 0; i < names.size(); ++i)
        if (categories & (1 << i))
            selectedNames << names.at(i);
    for (int i = 0; i < 2; ++i)
        if (states & (1 << i))
            selectedStates << stateText(i != 0);
    const QString scopeText = scope == 0   ? tr("All pages")
                              : scope == 1 ? tr("Page %1").arg(m_current + 1)
                                           : tr("Pages: %1").arg(range);
    m_content.filters =
        QStringList{scopeText, selectedNames.size() == names.size() ? tr("All categories") : selectedNames.join(", "),
                    selectedStates.join(" / ")}
            .join("   ·   ");
    const auto name = QFileInfo(m_data.b.title.isEmpty() ? m_data.a.title : m_data.b.title).fileName();
    m_content.title = tr("Image review report") + "   /   " + name;
    QMap<int, ReviewReportPage> groups;
    int resolved = 0;
    QSet<int> retained;
    for (int i = 0; i < state.issues.size(); ++i) {
        const auto& issue = state.issues.at(i);
        const int row = m_rows.at(i);
        if ((scope == 1 && row != m_current) || (pages && (row < 0 || !pages->testBit(row))) ||
            !(categories & (1 << issue.category)) || !(states & (issue.resolved ? 2 : 1)))
            continue;
        auto& page = groups[row < 0 ? count : row];
        page.row = row;
        const auto pair = state.rows.value(row);
        if (page.entries.isEmpty()) {
            page.a = m_data.a.pages.value(pair.a);
            page.b = m_data.b.pages.value(pair.b);
        }
        ReviewReportEntry entry;
        entry.issue = issue;
        entry.category = names.at(issue.category);
        entry.status = stateText(issue.resolved);
        entry.name = issue.detached() ? issue.previous->name : issue.missing() ? page.a.name : page.b.name;
        if (issue.previous && (issue.detached() || issue.previous->digest != page.b.digest))
            entry.name = tr("Earlier version: %1").arg(issue.previous->name);
        page.entries.append(std::move(entry));
        ++m_content.count;
        if (issue.resolved)
            ++resolved;
        retained.insert(issue.number);
    }
    m_selected.removeIf([&](auto it) { return !retained.contains(it.key()); });
    m_content.pages = groups.values();
    for (const auto& page : std::as_const(m_content.pages)) {
        const int a = state.rows.value(page.row).a;
        if (!hasLabels() || a < 0 || !m_data.a.layers.at(m_layer).pages.contains(a))
            continue;
        for (const auto& item : page.entries) {
            m_choices.append({item.issue.number, a});
            m_subjects.append(item.caption() + "   " + item.name);
        }
    }
    m_content.summary = tr("Pages: %1 · Issues: %2 · Open: %3")
                            .arg(groups.size() - groups.contains(count))
                            .arg(m_content.count)
                            .arg(m_content.count - resolved);
    emit changed();
}
QStringList ReviewReport::translations(int index) const
{
    auto values = labelTexts(index);
    for (auto& value : values) {
        value = value.simplified();
        if (value.size() > 80) {
            value.truncate(value.at(79).isHighSurrogate() ? 79 : 80);
            value += QStringLiteral("...");
        }
    }
    return values;
}
QString ReviewReport::preview(int index) const
{
    return index >= 0 && index < m_choices.size() ? m_selected.value(m_choices.at(index).number).text : QString{};
}
QStringList ReviewReport::labelTexts(int index) const
{
    QStringList values{tr("No translation")};
    if (!hasLabels() || index < 0 || index >= m_choices.size())
        return values;
    const auto& layer = m_data.a.layers.at(m_layer);
    const auto labels = layer.pages.value(m_choices.at(index).original);
    const auto visible = LabelVisibility::sourceIndexes(labels, {layer.groups.cbegin(), layer.groups.cend()});
    int number = 0;
    for (int row : visible) {
        const auto& label = labels.at(row);
        ++number;
        if (!label.text().trimmed().isEmpty())
            values << QStringLiteral("#%1  ").arg(number) + label.text();
    }
    return values;
}
int ReviewReport::selection(int index) const
{
    return index >= 0 && index < m_choices.size() ? m_selected.value(m_choices.at(index).number).index : 0;
}
void ReviewReport::select(int index, int translation)
{
    if (busy() || index < 0 || index >= m_choices.size() || translation < 0)
        return;
    const auto labels = labelTexts(index);
    if (translation >= labels.size())
        return;
    m_prepared.reset();
    const int number = m_choices.at(index).number;
    if (translation)
        m_selected.insert(number, {translation, labels.at(translation)});
    else
        m_selected.remove(number);
    m_content.warnings.clear();
    emit changed();
}
void ReviewReport::prepare()
{
    if (busy() || !count())
        return;
    auto content = m_content;
    content.filters.prepend(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm") + "   ·   ");
    m_prepared.reset();
    m_error.clear();
    qsizetype characters = 0;
    if (!m_selected.isEmpty())
        for (auto& page : content.pages)
            for (auto& item : page.entries) {
                const auto selected = m_selected.constFind(item.issue.number);
                if (selected == m_selected.cend())
                    continue;
                characters += selected->text.size();
                if (selected->text.size() > 65536 || characters > 2 * 1024 * 1024) {
                    m_error = ImageReviewReportService::tr(
                        "Cannot write the report. Check available space or select fewer pages.");
                    emit changed();
                    return;
                }
                item.translation = tr("Translation: %1").arg(selected->text);
            }
    m_cancel = std::make_shared<std::atomic_bool>(false);
    auto stop = m_cancel;
    using Result = std::expected<ReviewReportContent, QString>;
    auto* job = new QFutureWatcher<Result>(this);
    connect(job, &QFutureWatcherBase::finished, this, [this, job, stop] {
        job->deleteLater();
        if (m_cancel != stop)
            return;
        m_cancel.reset();
        if (!stop->load()) {
            const auto checked = job->result();
            if (!checked)
                m_error = checked.error();
            else {
                m_prepared = *checked;
                m_content.warnings = checked->warnings;
            }
        }
        emit changed();
        if (m_prepared)
            emit ready();
    });
    job->setFuture(QtConcurrent::run([content = std::move(content), stop]() mutable -> Result {
        try {
            if (auto status = Service::check(content, [stop] { return stop->load(); }); !status)
                return std::unexpected(status.error());
            return std::move(content);
        }
        catch (...) {
            return std::unexpected(tr("Could not check the images."));
        }
    }));
    emit changed();
}
std::optional<ReviewReportContent> ReviewReport::take(bool placeholders)
{
    if (!m_prepared || busy() || (!placeholders && !m_content.warnings.isEmpty()))
        return {};
    SessionStateStore().saveAnnotatedReviewReport(m_prepared->annotated());
    return std::exchange(m_prepared, std::nullopt);
}
void ReviewReport::save(const QString& path, Service::Format format, bool placeholders,
                        std::optional<QFileInfo> replacement)
{
    auto content = take(placeholders);
    if (!content)
        return;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    auto stop = m_cancel;
    auto* job = new QFutureWatcher<Service::Status>(this);
    connect(job, &QFutureWatcherBase::finished, this, [this, job, stop] {
        job->deleteLater();
        if (stop != m_cancel)
            return;
        m_cancel.reset();
        const auto result = job->result();
        if (!result && !stop->load())
            m_error = result.error();
        emit changed();
        if (result)
            emit saved();
    });
    job->setFuture(QtConcurrent::run([content = *content, path, format, placeholders, stop, replacement] {
        return Service::save(path, content, format, placeholders, [stop] { return stop->load(); }, replacement);
    }));
    emit changed();
}
} // namespace labelqt::services
