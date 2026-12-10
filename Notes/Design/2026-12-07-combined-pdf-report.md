# Combined PDF Report

2026-12-07. File → Combined PDF Report writes the Statistics, the Overview graphs and the
Daily reports of a period as one PDF file. Based on merge requests !117, !119 and !125.

## What the report holds

In this order, each section from a new page:

1. **Title page**: the period, the devices used in it, the number of nights with CPAP data,
   when it was created, and a table of contents.
2. **Statistics** of the period, with optional parts: changes to device settings, oximetry
   rows, device list.
3. **Overview**: the graphs now visible on the Overview tab, over the period.
4. **Daily**: the last night, the last 3, the last 7 or every night of the period, each as the
   Daily tab prints it.
5. **Index of nights** (when more than one night is printed): each night and its page.

The period is the last 7, 30 or 90 days counted back from the last night with CPAP data, or
two dates.

## Decisions

- **One pass.** Qt's PDF writer cannot go back to an earlier page, so a table of contents at
  the front can only give page numbers known before the pages are drawn. The Statistics and
  the Overview are measured first (cheap: no night is loaded), which is why they come before
  the nights. The length of a night's report depends on which graphs have data that night
  and is known only once the night is loaded and drawn, so the pages of single nights are
  listed on the last page. Measuring the nights first would mean loading every night twice.
- **Page numbers** run through the whole report as "Page n". "of m" is left out because the
  total is not known when the first pages are drawn. A report printed by itself (File → Print
  Report) keeps "Page n of m".
- **Page size** is not a choice of the report. It is the application preference "PDF page
  size" (A4 or US Letter), whose first-run default comes from the system's region: US Letter
  for the regions the Unicode locale data (CLDR 49, `paperSize`) lists, A4 elsewhere. No
  printer is asked. On Linux, where the print dialogs write a PDF file by default, the
  preference is also the dialog's starting paper.
- **Personal data** is not a choice of the report either: name and contact details follow
  View → Show Personal Data, as in the other printed reports. The window says which way the
  setting is. Device serial numbers have their own tick box, off by default; Preferences →
  Include Serial Number is a formatting option of the Statistics page and does not apply.
- **The Overview section prints what the Overview tab shows**, less the graphs with nothing
  in the period (`gGraph::hasDataBetween()`). Choose the graphs on the tab. A graph is kept
  when at least one day of the period gives it a bar, even a bar of height zero. The Daily
  report already left out graphs whose channel the night does not have.

## How it is built

| File | Part |
|---|---|
| `pdfreportdialog.*` | The window; remembers the choices per profile (`PdfReportOptions`, one JSON preference) |
| `pdfreportoptions.*` | The choices, the dates and nights they select, the page estimate |
| `pdfreportwriter.*` | Writes the file: measures, draws the sections, numbers the pages |
| `pdfreportcontents.*` | The title page and the index of nights as HTML |
| `htmlpages.*` | Lays HTML over printer pages, with a footer line; counts pages without drawing |
| `pdfpaper.*` | The page size preference and its default by region |
| `reports.*` | `Report::paint()` draws a Daily or Overview report onto an open printer; `PrintTarget` |
| `statistics.*` | `Statistics::periodHtml()` gives the Statistics for two dates without touching the page's saved mode |

- The Daily and Overview sections are drawn with the tabs themselves: the writer moves the
  Daily tab from night to night (`Daily::LoadDateNow`) and sets the Overview's range, and
  puts both back when it ends, however it ends.
- `Report::paint()` with `PrintTarget::measureOnly` lays a report out with the same painter
  as drawing does and returns its page count, drawing nothing.
- HTML pages are laid out at 96 units to the inch on every platform and scaled onto the
  printer, so text has the same size on paper everywhere.
- HTML pages are drawn with black text set explicitly (`drawDocumentPage()`). A document
  drawn the ordinary way takes the program's text colour, which is white in dark mode: the
  first report written in dark mode had a title page and Statistics with no visible text.
- The file is written to a temporary file and replaces the chosen file only when complete. A
  cancelled or failed report leaves an existing file as it was.
- Cancel is checked after each graph.

## Testing

Unit tests: `PdfPaperTests`, `PdfReportOptionsTests`, `PdfReportContentsTests`,
`HtmlPagesTests`, and three cases in `SummaryStatisticsTests` (a Statistics-only report, the
page size preference, cancel). Set `OSCAR_TEST_KEEP_PDF` to a folder to keep the PDFs these
tests write.

The Daily and Overview sections need the running program. Checked on 2026-12-07 with the
Windows build in dark mode, US Letter, a 30-day period with seven nights (30 pages): every
footer number matched the page's position, the contents page gave the right first page for
each section, and each index entry pointed at the first page of that night's report.

Still to be tested by hand:

- Daily and Overview tabs are back on their date, range and zoom afterwards;
- Cancel during the nights stops within a graph or two and leaves no file;
- A4; light mode; Show Personal Data off; the serial number tick box;
- a long report (all nights of 90 days): time taken and file size;
- macOS and Linux.

## Known limits

- The Daily tab can be seen stepping through the nights while the report is written.
- The file is large: about 0.9 MB a page of graphs (26 MB for the 30-page test report),
  because each graph is stored as an image, as in the existing printed reports.
- "About n pages" in the window is an estimate.
- The first run of the Statistics takes a moment for a long period and cannot be cancelled
  until it returns.
