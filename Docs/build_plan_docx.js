// Generates the Hebrew (RTL) plan + tracking Word document from data.json.
const fs = require('fs');
const {
  Document, Packer, Paragraph, TextRun, Table, TableRow, TableCell, WidthType,
  ShadingType, AlignmentType, HeadingLevel, BorderStyle, LevelFormat, Footer, PageNumber,
} = require('docx');

const data = JSON.parse(fs.readFileSync(process.argv[2] || 'data.json', 'utf8'));
const out = process.argv[3] || 'plan.docx';

const FONT = 'Arial';
const PAGE_W = 11906, MARGIN = 1134;            // A4, 2 cm margins
const CONTENT_W = PAGE_W - 2 * MARGIN;          // 9638 DXA
const ACCENT = '1F3A5F';

const run = (text, opts = {}) => new TextRun({ text, font: FONT, rightToLeft: true, ...opts });
const para = (children, opts = {}) => new Paragraph({
  bidirectional: true, alignment: AlignmentType.START,
  children: Array.isArray(children) ? children : [typeof children === 'string' ? run(children) : children],
  ...opts,
});
const h1 = (t) => new Paragraph({ heading: HeadingLevel.HEADING_1, bidirectional: true, alignment: AlignmentType.START, children: [run(t)] });
const LIST_IND = { start: 540, hanging: 300 };
const bullet = (t) => para([run('•\t' + t)], { indent: LIST_IND, tabStops: [] });
const numbered = (t, i) => para([run((i + 1) + '.\t' + t)], { indent: LIST_IND });

const h2 = (t) => new Paragraph({ heading: HeadingLevel.HEADING_2, bidirectional: true, alignment: AlignmentType.START, children: [run(t)] });
function explainer(ex) {
  if (!ex) return [];
  const out = [h1(ex.title), para(ex.intro)];
  for (const sec of ex.sections) {
    out.push(h2(sec.title));
    for (const p of sec.paras || []) out.push(para(p));
    for (const b of sec.bullets || []) out.push(bullet(b));
    if (sec.table) out.push(table(sec.table.headers, sec.table.rows, sec.table.widths), para(''));
  }
  return out;
}

const border = { style: BorderStyle.SINGLE, size: 4, color: 'BFBFBF' };
const borders = { top: border, bottom: border, left: border, right: border };

const STATUS_FILL = {
  'הושלם': 'D9EAD3',
  'בתהליך': 'FFF2CC',
  'קוד נכתב, ממתין לבנייה': 'FFF2CC',
  'לא התחיל': 'EFEFEF',
  'הושלם חלקית (כיול נדחה)': 'FCE5CD',
  'פועל, בכיול': 'FFF2CC',
  'נדחה': 'FCE5CD',
};

function table(headers, rows, widths, opts = {}) {
  const cell = (text, w, isHeader, fill) => new TableCell({
    borders, width: { size: w, type: WidthType.DXA },
    shading: { fill: isHeader ? ACCENT : (fill || 'FFFFFF'), type: ShadingType.CLEAR, color: 'auto' },
    margins: { top: 60, bottom: 60, left: 100, right: 100 },
    children: [para([run(String(text), { size: isHeader ? 19 : 18, bold: isHeader, color: isHeader ? 'FFFFFF' : '000000' })])],
  });
  return new Table({
    visuallyRightToLeft: true,
    width: { size: CONTENT_W, type: WidthType.DXA },
    columnWidths: widths,
    rows: [
      new TableRow({ tableHeader: true, children: headers.map((h, i) => cell(h, widths[i], true)) }),
      ...rows.map((r) => new TableRow({
        cantSplit: true,
        children: r.map((v, i) => cell(v, widths[i], false, opts.fillFor ? opts.fillFor(r, i) : null)),
      })),
    ],
  });
}

const spacer = () => para('', { spacing: { after: 60 } });

const done = data.stages.filter((s) => s[4] === 'הושלם').length;

const children = [
  new Paragraph({ heading: HeadingLevel.TITLE, bidirectional: true, alignment: AlignmentType.START, children: [run(data.title)] }),
  para([run(data.subtitle, { size: 28, color: ACCENT })], { spacing: { after: 120 } }),
  para([run(`גרסה ${data.version}  ·  עודכן ${data.updated}  ·  ${done} מתוך ${data.stages.length} שלבים הושלמו`, { size: 18, color: '666666' })],
    { border: { bottom: { style: BorderStyle.SINGLE, size: 6, color: ACCENT, space: 4 } }, spacing: { after: 240 } }),

  h1('1. מטרה'),
  para(data.goal),

  h1('2. הנחות עבודה'),
  ...data.assumptions.map((t, i) => numbered(t, i)),

  h1('3. החלטות ארכיטקטורה'),
  table(['החלטה', 'פירוט ונימוק'], data.decisions, [2600, CONTENT_W - 2600]),

  ...explainer(data.explainer),
  h1('5. סביבת הפיתוח'),
  table(['רכיב', 'ערך'], data.env, [2200, CONTENT_W - 2200]),

  h1('6. שלבים ומעקב מימוש'),
  table(['#', 'שלב', 'תוצר', 'קריטריון קבלה', 'סטטוס', 'תאריך'], data.stages,
    [450, 1450, 2850, 2138, 1500, 1250],
    { fillFor: (r, i) => (i === 4 ? STATUS_FILL[r[4]] : null) }),
  spacer(),
  para([run('מחוץ לשלב 1: כמה ישויות, תקשורת ממשית בין התוכנות, הקלטה, אורקסטרטור ו-Simulink. ההחלטות בפרק 3 משאירות להם מקום.', { size: 18, italics: true, color: '555555' })]),

  h1('7. המשך הדרך'),
  ...data.roadmap.map((t, i) => numbered(t, i)),

  h1('8. נושאים פתוחים וסיכונים'),
  table(['נושא', 'פירוט', 'מצב'], data.issues, [2200, CONTENT_W - 2200 - 1500, 1500]),

  h1('9. יומן ביצוע'),
  table(['תאריך', 'פעולה'], data.log, [1300, CONTENT_W - 1300]),
];

const doc = new Document({
  creator: 'Claude', title: `${data.title} - ${data.subtitle}`,
  styles: {
    default: { document: { run: { font: FONT, size: 21 }, paragraph: { spacing: { after: 100, line: 276 } } } },
    paragraphStyles: [
      { id: 'Title', name: 'Title', basedOn: 'Normal', next: 'Normal', run: { font: FONT, size: 40, bold: true, color: ACCENT }, paragraph: { spacing: { before: 0, after: 60 }, keepNext: true } },
      { id: 'Heading1', name: 'Heading 1', basedOn: 'Normal', next: 'Normal', quickFormat: true, run: { font: FONT, size: 28, bold: true, color: ACCENT }, paragraph: { spacing: { before: 300, after: 120 }, keepNext: true, outlineLevel: 0 } },
      { id: 'Heading2', name: 'Heading 2', basedOn: 'Normal', next: 'Normal', quickFormat: true, run: { font: FONT, size: 24, bold: true, color: ACCENT }, paragraph: { spacing: { before: 220, after: 80 }, keepNext: true, outlineLevel: 1 } },
    ],
  },
  numbering: {
    config: [
      { reference: 'bullets', levels: [{ level: 0, format: LevelFormat.BULLET, text: '•', alignment: AlignmentType.START, style: { paragraph: { indent: { right: 540, hanging: 270 } } } }] },
      { reference: 'roadmap', levels: [{ level: 0, format: LevelFormat.DECIMAL, text: '%1.', alignment: AlignmentType.START, style: { paragraph: { indent: { right: 540, hanging: 360 } } } }] },
      { reference: 'numbers', levels: [{ level: 0, format: LevelFormat.DECIMAL, text: '%1.', alignment: AlignmentType.START, style: { paragraph: { indent: { right: 540, hanging: 360 } } } }] },
    ],
  },
  sections: [{
    properties: { page: { size: { width: PAGE_W, height: 16838 }, margin: { top: MARGIN, bottom: MARGIN, left: MARGIN, right: MARGIN } } },
    footers: {
      default: new Footer({ children: [new Paragraph({ alignment: AlignmentType.CENTER, children: [new TextRun({ children: [PageNumber.CURRENT], font: FONT, size: 16, color: '888888' })] })] }),
    },
    children,
  }],
});

Packer.toBuffer(doc).then((buf) => { fs.writeFileSync(out, buf); console.log('wrote', out); });
