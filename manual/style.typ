// Shared by the two books. Compile with the repository as the Typst root.
#let version = json("../version.json").version
#let ink = rgb("#172c39")
#let teal = rgb("#006d69")
#let detail = rgb("#49606d")
#let sans = ("Source Han Sans", "DejaVu Sans")
#let serif = ("Source Han Serif", "DejaVu Serif")
#let ui(body) = text(font: sans, weight: "bold", fill: teal, body)

#let manga-credit = [
  示例漫画：#link("https://www.pixiv.net/artworks/53746064")[#ui[《天狗の新聞屋さん》]]（Pixiv）#linebreak()
  制作方：ベルの巣　首发日期：2015 年 5 月 10 日
]

#let book(mobile: false, body) = {
  let edition = if mobile { "Android 移动端" } else { "电脑端" }
  set document(title: "LabelQt " + version + " · " + edition + "使用手册", author: "LabelQt")
  set page(
    width: if mobile { 154mm } else { 185mm },
    height: if mobile { 250mm } else { 260mm },
    margin: (x: if mobile { 12mm } else { 16mm }, top: 20mm, bottom: 18mm),
    header: [
      #set text(font: sans, size: 9pt, fill: detail)
      #ui[LabelQt]  /  #version #h(1fr) #(edition + "使用手册")
      #v(2pt)
      #line(length: 100%, stroke: 0.6pt + rgb("#a7c7c7"))
    ],
    footer: context [
      #set text(font: sans, size: 9pt, fill: detail)
      LabelQt #h(1fr) #ui[#counter(page).display()] / #counter(page).final().first()
    ],
  )
  set text(lang: "zh", region: "CN", font: serif, size: if mobile { 10.6pt } else { 11.6pt }, fill: ink)
  set par(leading: 0.65em, spacing: 0.95em)
  set enum(indent: 0.1em, body-indent: 0.55em, spacing: 0.8em, numbering: n => ui(str(n) + "."))
  set heading(numbering: n => (if n < 10 { "0" } else { "" }) + str(n))
  show heading: set text(font: sans, size: if mobile { 17pt } else { 19pt }, fill: ink)
  show strong: set text(font: sans, fill: teal)
  show raw: set text(font: ("DejaVu Sans Mono", "Source Han Sans"), fill: teal)
  show outline: set text(font: sans, size: 10pt)
  body
}

#let contents() = {
  v(4pt)
  ui[目录]
  set par(spacing: 0.9em)
  outline(title: none, depth: 1)
}

#let aside(title, body) = block(
  width: 100%, inset: (x: 10pt, y: 8pt), fill: rgb("#edf6f5"),
  stroke: (left: 2pt + teal), breakable: false,
)[
  #set text(font: sans, size: 0.91em)
  #ui(title) #h(4pt) #body
]

// Query metadata without loading images, even when an asset is missing.
#let files = json(bytes(sys.inputs.at("screenshot-files", default: "null")))
#let shot(file, caption) = block(width: 100%, breakable: false)[
  #metadata(file) <manual-screenshot>
  #if files != none and file not in files {
    block(width: 100%, height: 35mm, fill: luma(95%), align(center + horizon, file))
  } else {
    image("assets/" + file, width: 100%, alt: caption)
  }
  #v(3pt)
  #align(center, text(font: sans, size: 8.6pt, fill: detail, caption))
]

#let phones(a, b) = grid(columns: (1fr, 1fr), gutter: 5mm, shot(..a), shot(..b))
