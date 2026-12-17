#include "ui/widgets/OperationMessageLabel.h"

#include <algorithm>

OperationMessageLabel::OperationMessageLabel(QWidget* parent) : QLabel(parent)
{
    setTextFormat(Qt::RichText);
    hide();
    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        clear();
        hide();
    });
}

void OperationMessageLabel::showMessage(const QString& prefix, const QString& message, const QStringList& groups,
                                        const QVector<labelqt::core::LabelGroupStyle>& styles)
{
    // Match the longest group in the original message. Never search generated markup or HTML entities.
    QString html = prefix.toHtmlEscaped() + QLatin1Char(' ');
    const auto count = std::min(groups.size(), styles.size());
    qsizetype plainStart = 0;
    for (qsizetype pos = 0; pos < message.size();) {
        const auto remaining = QStringView(message).sliced(pos);
        qsizetype matched = 0;
        QColor color;
        for (qsizetype i = 0; i < count; ++i) {
            const auto& group = groups.at(i);
            if (group.size() > matched && styles.at(i).groupColor.isValid() && remaining.startsWith(group)) {
                matched = group.size();
                color = styles.at(i).groupColor;
            }
        }
        if (!matched) {
            ++pos;
            continue;
        }
        html += message.sliced(plainStart, pos - plainStart).toHtmlEscaped();
        html += QStringLiteral("<span style=\"color:%1; font-weight:600;\">%2</span>")
                    .arg(color.name(), message.sliced(pos, matched).toHtmlEscaped());
        pos += matched;
        plainStart = pos;
    }
    html += message.sliced(plainStart).toHtmlEscaped();
    setText(html);
    show();
    m_timeout.start(5000);
}
