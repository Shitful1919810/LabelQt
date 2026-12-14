#include "ReviewReportWriter.h"
#include <QBuffer>

namespace labelqt::services {
namespace {
class HtmlWriter final : public ReviewReportWriter {
    QIODevice& out;
    bool interactive{};
    bool write(const QString& text)
    {
        const auto bytes = text.toUtf8();
        return out.write(bytes) == bytes.size();
    }
    bool picture(const QImage& image, const QString& role)
    {
        if (image.isNull())
            return true;
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        if (!image.save(&buffer, "JPEG", 92))
            return false;
        return write("<img alt=\"" + role + "\" src=\"data:image/jpeg;base64," +
                     QString::fromLatin1(buffer.data().toBase64()) + "\">");
    }
    bool evidence(const ReportPageView& view, const ReviewReportEntry& e)
    {
        const auto tile = view.tile(e);
        if (!tile)
            return false;
        if (tile->a.isNull() && tile->b.isNull())
            return true;
        if (!write("<div class=tiles>"))
            return false;
        for (auto* image : {&tile->a, &tile->b}) {
            if (image->isNull())
                continue;
            const auto side = image == &tile->a ? QStringLiteral("A") : QStringLiteral("B");
            if (!write("<figure>") || (!tile->a.isNull() && !write("<figcaption>" + side + "</figcaption>")) ||
                !picture(*image, side) || !write("</figure>"))
                return false;
        }
        return write("</div>");
    }

public:
    explicit HtmlWriter(QIODevice& device) : out(device) {}
    bool begin(const ReviewReportContent& content) override
    {
        auto title = content.title.toHtmlEscaped();
        return write(QStringLiteral("<!doctype html><meta charset=utf-8><meta name=viewport "
                                    "content='width=device-width, initial-scale=1'><title>") +
                     title + QStringLiteral(R"(</title><style>
*{box-sizing:border-box}body{max-width:1320px;margin:auto;padding:2rem;color:#192930;font:16px/1.55 system-ui,sans-serif;overflow-wrap:anywhere}
h1,h2,h3,p,figure,blockquote{margin:0}h1{font-size:1.55rem;color:#10675d}header{color:#53606e}
header strong{color:#156655}section{margin-top:2rem;break-before:page}section:first-of-type{break-before:auto}
h2,h3,.tiles{display:flex;align-items:center;gap:12px}h2{border-bottom:2px solid #213b3d;padding-bottom:12px;flex-wrap:wrap}
small{font-size:1rem;font-weight:500;color:#53606e}h2 small:last-child,h3 span{margin-left:auto}
h3{font-size:1.15rem;line-height:1.35}h3 b{background:var(--status);font:700 1rem/1.8 system-ui;color:white;border-radius:4px;min-width:2rem;text-align:center;padding:0 6px}
h3 span{color:var(--status);font-size:.94rem}article{--status:#bb3918;min-width:0;border-bottom:1px solid #d5dddd;padding:18px 0;break-inside:avoid}
article.done{--status:#087663}aside{color:#914008}
p,blockquote{margin-top:.45rem;white-space:pre-wrap;text-wrap:balance}blockquote{color:#12675d;padding-left:1rem;border-left:3px solid #228574}
.tiles{margin-top:.65rem}figure{min-width:0;flex:1;position:relative}figcaption{position:absolute;background:white;padding:0 .4rem;font-weight:bold}
img{display:block;width:100%;height:auto}.tiles img{height:clamp(170px,19vw,285px);object-fit:contain}
.items,.spread{display:grid;column-gap:24px}.items{grid-template-columns:repeat(var(--cols),minmax(0,1fr))}
.spread{grid-template-columns:44% minmax(0,1fr);margin-top:1rem;gap:32px}
.spread .items{display:flex;flex-direction:column;justify-content:space-evenly}
.spread article{padding:1rem .5rem}.spread article:hover,.spread article:focus{background:#eef6f5}
.map{align-self:start;position:sticky;top:10px;width:fit-content;max-width:100%;margin:auto auto 0}
.spread .map{margin:0 auto}.map img{width:auto;max-width:100%;max-height:95vh}.map i{position:absolute;display:none;pointer-events:none;box-shadow:0 0 0 3px #fff,0 0 0 6px #145bc4}
.overview img{max-height:340px;object-fit:contain;margin:1rem auto 0}
@media(max-width:950px){body{padding:1rem}.items{grid-template-columns:repeat(2,minmax(0,1fr))}}
@media(max-width:680px){.items,.spread{display:block}.map{position:relative;top:0}.tiles img{height:auto}h2 small:last-child{margin-left:0}}
@page{size:A4 landscape;margin:10mm}
@media print{body{padding:0;font-size:10pt}.map{position:relative;top:0}.map img{max-height:152mm}.tiles img{height:49mm}h3 b{print-color-adjust:exact}article{padding:8px 0}}
</style><header><h1>)") +
                     title + "</h1>" + content.filters.toHtmlEscaped() + "<br><strong>" +
                     content.summary.toHtmlEscaped() + "</strong></header>");
    }
    bool page(const ReportPageView& v, const ImageReviewReportService::Canceled& stop) override
    {
        const bool spread = v.annotated && !v.overview.isNull();
        if (!write("<section><h2>" + v.name.toHtmlEscaped() + "<small>" + v.heading.toHtmlEscaped() +
                   "</small><small>" + v.totals.toHtmlEscaped() + "</small></h2>"))
            return false;
        if (!v.overview.isNull()) {
            if (!write(spread ? "<div class=spread><figure class=map>" : "<figure class=overview>") ||
                !picture(v.overview, "B"))
                return false;
            interactive |= spread;
            if (spread)
                for (const auto& e : v.page.entries) {
                    if (stop())
                        return false;
                    if (!e.result)
                        continue;
                    auto r = e.issue.region;
                    if (r.isNull())
                        r = r.adjusted(-.014, -.014, .014, .014);
                    if (!write(QStringLiteral("<i id='mark%1' style='left:%2%;top:%3%;width:%4%;height:%5%'></i>")
                                   .arg(e.issue.number)
                                   .arg(100 * r.x())
                                   .arg(100 * r.y())
                                   .arg(100 * r.width())
                                   .arg(100 * r.height())))
                        return false;
                }
            if (!write("</figure>"))
                return false;
        }
        if (!write(QStringLiteral("<div class=items style='--cols:%1'>").arg(v.columns)))
            return false;
        for (const auto& e : v.page.entries) {
            if (stop())
                return false;
            auto id = QString::number(e.issue.number);
            if (!write(QStringLiteral("<article tabindex='0' data-mark='mark") + id + "' class='" +
                       (e.issue.resolved ? "done" : "open") + "'><h3><b>#" + id + "</b> " + e.category.toHtmlEscaped() +
                       "<span>" + e.status.toHtmlEscaped() + "</span></h3>"))
                return false;
            if (e.name != v.name && !write("<small>" + e.name.toHtmlEscaped() + "</small>"))
                return false;
            if (!evidence(v, e))
                return false;
            if (!e.warning.isEmpty() && !write("<aside>" + e.warning.toHtmlEscaped() + "</aside>"))
                return false;
            if (!e.issue.note.isEmpty() && !write("<p>" + e.issue.note.toHtmlEscaped() + "</p>"))
                return false;
            if (!e.translation.isEmpty() && !write("<blockquote>" + e.translation.toHtmlEscaped() + "</blockquote>"))
                return false;
            if (!write("</article>"))
                return false;
        }
        return write(spread ? "</div></div></section>" : "</div></section>");
    }
    bool finish() override
    {
        if (!interactive)
            return true;
        return write(QStringLiteral(R"(<script>
for (const item of document.querySelectorAll('.spread article')) {
 const box = document.getElementById(item.dataset.mark);
 if (!box) continue;
 const refresh = () => box.style.display = item.matches(':hover,:focus-visible') ? 'block' : 'none';
 for(const event of ['mouseenter','mouseleave','focus','blur']) item.addEventListener(event,refresh);
}
</script>)"));
    }
};
} // namespace
std::unique_ptr<ReviewReportWriter> ReviewReportWriter::html(QIODevice& device)
{
    return std::make_unique<HtmlWriter>(device);
}
} // namespace labelqt::services
