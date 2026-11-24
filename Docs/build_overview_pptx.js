const pptxgen = require("pptxgenjs");
const React = require("react");
const RDS = require("react-dom/server");
const sharp = require("sharp");
const fa = require("react-icons/fa");
const { applyTheme } = require("/root/.claude/skills/synced/5b1b5a07-ee3d-45cc-831c-460523ceed40_eb373666-f398-453e-acbd-34da143ae6e1/pptx/scripts/apply_theme.js");

// light palette, same tones as the alternatives-comparison deck
const HEX = {
  bg: "F6F4EE", panel: "FBFBF8", panel2: "E3EDF8", text: "14213D", dim: "3E4A5E",
  accent: "A9481F", accent2: "2B5C9E", ok: "2E7D4F", warn: "9A6416", red: "B3261E", foreign: "6B4FA0",
  border: "D9D4C7", cover: "14213D", coverText: "F6F4EE", coverDim: "D6DCE8", coverAccent: "F2B48F",
};
const THEME = {
  name: "SimSpark Light",
  headFontFace: "Arial", bodyFontFace: "Arial",
  colors: {
    dk1: HEX.text, lt1: HEX.bg, dk2: HEX.dim, lt2: HEX.panel,
    accent1: HEX.accent, accent2: HEX.accent2, accent3: HEX.ok, accent4: HEX.warn, accent5: HEX.red, accent6: HEX.foreign,
    hlink: HEX.accent2, folHlink: HEX.foreign,
  },
};

const pres = new pptxgen();
pres.layout = "LAYOUT_WIDE"; // 13.333 x 7.5
pres.theme = { headFontFace: THEME.headFontFace, bodyFontFace: THEME.bodyFontFace };
pres.title = "SimSpark - מחולל תרחישים: סקירה";
pres.author = "SimSpark";
pres.rtlMode = true;
const C = pres.SchemeColor;
// scheme aliases
const BG = C.background1, TXT = C.text1, PANEL = C.background2, DIM = C.text2;
const ACC = C.accent1, ACC2 = C.accent2, OK = C.accent3, WARN = C.accent4, RED = C.accent5, FOR = C.accent6;

const W = 13.333;
const RTL = { rtlMode: true, align: "right" };

// ---------------------------------------------------------------- layouts
pres.defineSlideMaster({
  title: "SS_TITLE",
  background: { color: HEX.cover },
  objects: [
    { placeholder: { options: { name: "title", type: "title", x: 0.8, y: 2.35, w: 11.7, h: 1.5, fontSize: 40, bold: true, color: HEX.coverText, align: "right", valign: "bottom", rtlMode: true, margin: 0 }, text: "" } },
    { placeholder: { options: { name: "body", type: "body", x: 0.8, y: 4.0, w: 11.7, h: 1.0, fontSize: 18, color: HEX.coverDim, align: "right", valign: "top", rtlMode: true, margin: 0 }, text: "" } },
  ],
});
pres.defineSlideMaster({
  title: "SS_CONTENT",
  background: { color: BG },
  margin: [0.5, 0.6, 0.5, 0.6],
  slideNumber: { x: 0.45, y: 7.0, w: 0.6, h: 0.3, color: DIM, fontSize: 10, fontFace: "Arial" },
  objects: [
    { text: { text: "SimSpark · סקירת התכנית", options: { x: 8.7, y: 7.0, w: 4.0, h: 0.3, fontSize: 10, color: DIM, align: "right", rtlMode: true, margin: 0 } } },
    { placeholder: { options: { name: "title", type: "title", x: 0.6, y: 0.35, w: 12.1, h: 0.75, fontSize: 30, bold: true, color: TXT, align: "right", valign: "middle", rtlMode: true, margin: 0 }, text: "" } },
    { placeholder: { options: { name: "body", type: "body", x: 0.6, y: 1.05, w: 12.1, h: 0.45, fontSize: 15, color: DIM, align: "right", valign: "top", rtlMode: true, margin: 0 }, text: "" } },
  ],
});

// ---------------------------------------------------------------- helpers
async function icon(Comp, color) {
  const svg = RDS.renderToStaticMarkup(React.createElement(Comp, { color: "#" + color, size: 256 }));
  const png = await sharp(Buffer.from(svg)).resize(256, 256).png().toBuffer();
  return "image/png;base64," + png.toString("base64");
}
const ICONS = {};
async function loadIcons() {
  const list = {
    globe: [fa.FaGlobe, HEX.accent2], server: [fa.FaServer, HEX.accent2], cubes: [fa.FaCubes, HEX.accent2],
    robot: [fa.FaRobot, HEX.foreign], tools: [fa.FaTools, HEX.accent2], lan: [fa.FaNetworkWired, HEX.accent2],
    plug: [fa.FaPlug, HEX.dim], relay: [fa.FaExchangeAlt, HEX.bg], clock: [fa.FaClock, HEX.accent2],
    lock: [fa.FaLock, HEX.accent2], cloud: [fa.FaCloud, HEX.accent2], shield: [fa.FaShieldAlt, HEX.accent2],
    layers: [fa.FaLayerGroup, HEX.accent2], car: [fa.FaCarSide, HEX.accent2], stop: [fa.FaHandPaper, HEX.red],
    puzzle: [fa.FaPuzzlePiece, HEX.foreign], signin: [fa.FaSignInAlt, HEX.accent2], sync: [fa.FaSyncAlt, HEX.accent2],
    eye: [fa.FaEye, HEX.accent2], bolt: [fa.FaBolt, HEX.warn], route: [fa.FaRoute, HEX.accent2], db: [fa.FaDatabase, HEX.accent2],
    tunnel: [fa.FaRandom, HEX.accent2], home: [fa.FaHome, HEX.accent2], relayL: [fa.FaExchangeAlt, HEX.accent2],
    flag: [fa.FaFlagCheckered, HEX.accent2], list: [fa.FaListUl, HEX.accent2],
  };
  for (const k in list) ICONS[k] = await icon(list[k][0], list[k][1]);
}

function iconDot(s, key, x, y, d = 0.55, fill = PANEL, name) {
  s.addShape(pres.shapes.OVAL, { x, y, w: d, h: d, fill: { color: fill }, line: { color: HEX.border, width: 1 }, objectName: (name || key) + " circle" });
  const p = d * 0.26;
  s.addImage({ data: ICONS[key], x: x + p, y: y + p, w: d - 2 * p, h: d - 2 * p, objectName: (name || key) + " icon" });
}

// card: icon on the right (RTL), title + lines right-aligned
function card(s, o) {
  const { x, y, w, h, icon: ic, title, sub, glow, dashed, fill, titleSize = 16, subSize = 13, name } = o;
  s.addShape(pres.shapes.ROUNDED_RECTANGLE, {
    x, y, w, h, rectRadius: 0.08, fill: { color: fill || PANEL },
    line: { color: glow ? HEX.accent : HEX.border, width: glow ? 2 : 1, dashType: dashed ? "dash" : "solid" },
    shadow: glow ? { type: "outer", color: HEX.accent, blur: 12, offset: 0, angle: 90, opacity: 0.45 } : undefined,
    objectName: name + " card",
  });
  const pad = 0.18, d = 0.55;
  if (ic) iconDot(s, ic, x + w - pad - d, y + pad, d, glow ? ACC : BG, name);
  const tx = x + pad, tw = w - 2 * pad - (ic ? d + 0.15 : 0);
  s.addText(title, { x: tx, y: y + pad, w: tw, h: d, fontSize: titleSize, bold: true, color: TXT, valign: "middle", margin: 0, isTextBox: true, objectName: name + " title", ...RTL });
  if (sub) {
    const runs = Array.isArray(sub)
      ? sub.map((t, i) => ({ text: t, options: { bullet: { indent: 12 }, breakLine: i < sub.length - 1, paraSpaceAfter: 3 } }))
      : sub;
    s.addText(runs, { x: x + pad, y: y + pad + d + 0.08, w: w - 2 * pad, h: h - pad * 2 - d - 0.08, fontSize: subSize, color: DIM, valign: "top", margin: 0, isTextBox: true, objectName: name + " text", ...RTL });
  }
}

function line(s, x1, y1, x2, y2, o = {}) {
  const x = Math.min(x1, x2), y = Math.min(y1, y2), w = Math.abs(x2 - x1), h = Math.abs(y2 - y1);
  // a LINE goes from its top-left to bottom-right; flipV makes it bottom-left to top-right
  const rising = w > 0 && h > 0 && ((x2 > x1 && y2 < y1) || (x2 < x1 && y2 > y1));
  const reversed = (x2 < x1) || (w === 0 && y2 < y1);
  const opt = {
    x, y, w: Math.max(w, 0.0001), h: Math.max(h, 0.0001),
    line: { color: o.color || HEX.accent, width: o.width || 2, dashType: o.dash ? "dash" : "solid",
      beginArrowType: (reversed ? o.end : o.begin) ? "triangle" : undefined,
      endArrowType: (reversed ? o.begin : o.end) ? "triangle" : undefined },
    flipV: rising, objectName: o.name || "connector",
  };
  s.addShape(pres.shapes.LINE, opt);
}
function label(s, text, x, y, w, o = {}) {
  s.addText(text, { x, y, w, h: o.h || 0.3, fontSize: o.size || 11, color: o.color || DIM, margin: 0, isTextBox: true, align: o.align || "center", rtlMode: true, valign: "middle", objectName: "label " + text.slice(0, 20), bold: o.bold });
}
function newSlide(section, title, sub) {
  const s = pres.addSlide({ masterName: "SS_CONTENT", sectionTitle: section });
  s.addText(title, { placeholder: "title" });
  if (sub) s.addText(sub, { placeholder: "body" });
  return s;
}

// ---------------------------------------------------------------- slides
function rect(s, x, y, w, h, fill, lineColor, name, radius = 0.08) {
  s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x, y, w, h, rectRadius: radius, fill: { color: fill }, line: { color: lineColor || HEX.border, width: 1 }, objectName: name });
}
function txt(s, text, x, y, w, h, o = {}) {
  s.addText(text, { x, y, w, h, fontSize: o.size || 14, color: o.color || TXT, bold: o.bold, valign: o.valign || "top", margin: 0, isTextBox: true, objectName: o.name || "text", rtlMode: true, align: o.align || "right", fontFace: o.font, paraSpaceAfter: o.psa });
}

async function build() {
  await loadIcons();

  // 1 cover
  pres.addSection({ title: "פתיחה" });
  let s = pres.addSlide({ masterName: "SS_TITLE", sectionTitle: "פתיחה" });
  s.addText("מחולל תרחישים מבוסס Unreal 5.8", { placeholder: "title" });
  s.addText("סקירה: מטרה, הנחות, ארכיטקטורה, ביזור, סביבה ושלבים · תכנית עבודה גרסה 2.5 · נובמבר 2026", { placeholder: "body" });
  s.addText("SimSpark", { x: 0.8, y: 1.0, w: 11.7, h: 0.5, fontSize: 18, bold: true, color: HEX.coverAccent, align: "right", margin: 0, isTextBox: true, objectName: "brand" });
  const cx = 2.4, cy = 5.75;
  for (const [dx, dy] of [[-1.3, -0.75], [1.3, -0.75], [-1.5, 0.5], [1.5, 0.5], [0, 1.0]]) line(s, cx, cy, cx + dx, cy + dy, { color: "5A6A86", width: 1.5, name: "hub spoke" });
  for (const [dx, dy, k] of [[-1.3, -0.75, "cubes"], [1.3, -0.75, "robot"], [-1.5, 0.5, "globe"], [1.5, 0.5, "tools"], [0, 1.0, "lan"]]) iconDot(s, k, cx + dx - 0.3, cy + dy - 0.3, 0.6, PANEL, "hub node");
  iconDot(s, "relay", cx - 0.5, cy - 0.5, 1.0, ACC, "hub centre");
  s.addNotes("סקירה ברמה גבוהה של פרקים 1 עד 6 במסמך התכנית.");

  // 2 goal
  pres.addSection({ title: "מטרה והנחות" });
  s = newSlide("מטרה והנחות", "1 · מטרה: מחולל שרץ באותה זירה עם ה-UUT");
  rect(s, 0.6, 1.55, 12.1, 2.2, PANEL, HEX.accent, "goal statement box");
  txt(s, "מחולל תרחישים ב-Unreal Engine 5.8 שמנהל את הישויות הדינאמיות בבסנ\"ג, ומסונכרן בזמן אמת עם הסימולטורים של ה-UUT, כלי העזר והאורקסטרטור, בסגנון Multiplayer.", 0.95, 1.75, 11.4, 1.8, { size: 24, valign: "middle", name: "goal statement" });
  const pillars = [["globe", "זירה אחת", "בסנ\"ג מעוגן גאוגרפית, אירועים וישויות משותפים"], ["clock", "זמן אמת", "כל המשתתפים רואים את אותו עולם באותו זמן"], ["route", "עבודה מדורגת", "מתחילים בגבעת נילי ובישות אחת, ומרחיבים בשלבים"]];
  pillars.forEach((p, i) => { const cw = 3.9, x = W - 0.6 - cw - i * (cw + 0.2); card(s, { x, y: 4.15, w: cw, h: 2.2, icon: p[0], title: p[1], sub: p[2], name: "pillar " + i, subSize: 15, titleSize: 18 }); });
  s.addNotes("הפרק הראשון במסמך: המטרה במשפט אחד, ושלושת העקרונות שמכוונים את התכנון.");

  // 3 assumptions
  s = newSlide("מטרה והנחות", "2 · הנחות עבודה: על מה התכנון נשען");
  const asm = [["תרחישים קטנים", "מעט ישויות והתנהגות פשוטה בשלב הראשון"], ["כמה תוכנות נפרדות באותה זירה", "סימולטורי UUT ב-UE5 (לפעמים Simulink), המחולל וכלי עזר"], ["בסנ\"ג מעוגן גאוגרפית", "מתחילים מהבסנ\"ג הקיים של גבעת נילי"], ["הרצה בסביבות משולבות", "SITL ו-HIL"], ["חיבור ל-DIS ו-HLA לא נדרש כרגע", "נכנס לתכנית ההמשך כגשרים"]];
  asm.forEach((a, i) => {
    const y = 1.6 + i * 1.02;
    rect(s, 0.6, y, 12.1, 0.85, PANEL, HEX.border, "assumption " + i);
    s.addShape(pres.shapes.OVAL, { x: 11.95, y: y + 0.15, w: 0.55, h: 0.55, fill: { color: ACC }, line: { color: HEX.accent, width: 1 }, objectName: "assumption num " + i });
    txt(s, String(i + 1), 11.95, y + 0.15, 0.55, 0.55, { size: 16, bold: true, color: BG, align: "center", valign: "middle", name: "assumption digit " + i });
    txt(s, a[0], 7.3, y, 4.45, 0.85, { size: 17, bold: true, valign: "middle", name: "assumption title " + i });
    txt(s, a[1], 0.9, y, 6.2, 0.85, { size: 16, color: DIM, valign: "middle", name: "assumption text " + i });
  });
  s.addNotes("חמש ההנחות מהפרק השני. ההנחה החמישית עודכנה: גשרי DIS ו-HLA נכנסו לתכנית ההמשך.");

  // 4 decisions
  pres.addSection({ title: "ארכיטקטורה" });
  s = newSlide("ארכיטקטורה", "3 · החלטות ארכיטקטורה מרכזיות");
  const dec = [
    ["route", "קואורדינטות גאוגרפיות", "הכול נשמר ב-WGS-84 ומומר לעולם של Unreal דרך העיגון של המפה"],
    ["clock", "שעון בצעד קבוע", "1/60 שנייה, מנותק מהרינדור, עם האצה עד x16. תנאי ל-SITL ול-HIL"],
    ["db", "מצב ישות כרשומה", "רשומה אחת, נפרדת מהגרפיקה, היא מה שעובר ברשת"],
    ["sync", "פס ייעודי, לא Replication", "בעלות לכל ישות, ישויות רפאים ו-Dead Reckoning, בסגנון DIS"],
    ["puzzle", "הליבה כ-Plugin", "ScenarioCore נפרד מהמפה, כדי לשלב אותו גם בסימולטורי ה-UUT"],
    ["globe", "Web כממשק העיקרי", "דפדפן מעל שער ו-API, 2D ו-3D. הפאנל ב-Unreal נשאר כלי הנדסי"],
  ];
  dec.forEach((d, i) => { const col = i % 3, row = Math.floor(i / 3), cw = 3.9, ch = 2.35; card(s, { x: W - 0.6 - cw - col * (cw + 0.2), y: 1.6 + row * (ch + 0.25), w: cw, h: ch, icon: d[0], title: d[1], sub: d[2], name: "decision " + i, subSize: 15, titleSize: 17 }); });
  s.addNotes("שש מתוך ההחלטות בפרק השלישי. שאר ההחלטות (Simulink דרך Unreal, מניעת התנגשות בין רכבים, WebGL, שני ממשקים) מפורטות במסמך.");

  // 5 sync
  s = newSlide("ארכיטקטורה", "4 · ביזור וסנכרון: כמה מחשבים, עולם אחד");
  card(s, { x: 9.6, y: 1.75, w: 3.1, h: 1.6, icon: "cubes", title: "המחולל", sub: "ישויות התרחיש והשעון המוביל", name: "node generator", subSize: 14 });
  card(s, { x: 4.75, y: 1.75, w: 3.85, h: 1.6, icon: "relay", title: "פס הסנכרון", sub: "מצב ישויות, אירועים ושעון. ברשת מקומית multicast, ובאינטרנט דרך ממסר", glow: true, name: "node bus", subSize: 13 });
  card(s, { x: 0.6, y: 1.75, w: 3.15, h: 1.6, icon: "robot", title: "סימולטור UUT", sub: "הרובוט הנבדק, מפורסם לכולם", name: "node uut", subSize: 14 });
  line(s, 9.6, 2.55, 8.6, 2.55, { begin: true, end: true, name: "gen-bus" });
  line(s, 4.75, 2.55, 3.75, 2.55, { begin: true, end: true, name: "bus-uut" });
  const rules = [["shield", "בעלות", "לכל ישות בעלים אחד. רק הוא מזיז אותה ומשדר את המצב שלה"], ["car", "רפאים", "אצל כל השאר הישות היא עותק עם גוף והתנגשות, כך שאפשר לעצור מולה"], ["bolt", "Dead Reckoning", "שולחים רק כשיש סטייה. המקבל ממשיך את התנועה בעצמו"], ["flag", "שעון משותף", "שעון מוביל אחד, ו-Play ו-Stop מתפשטים לכולם"]];
  rules.forEach((r, i) => { const cw = 2.9, x = W - 0.6 - cw - i * (cw + 0.17); card(s, { x, y: 3.85, w: cw, h: 2.5, icon: r[0], title: r[1], sub: r[2], name: "rule " + i, subSize: 14, titleSize: 16 }); });
  s.addNotes("הפרק הרביעי בשפה פשוטה. אין שרת מרכזי שמחשב את כל התנועה: כל תוכנה מחשבת את הישויות שלה ומשדרת אותן.");

  // 6 env
  s = newSlide("ארכיטקטורה", "5 · סביבת הפיתוח: על מה זה רץ");
  const env = [["מנוע", "Unreal Engine 5.8.4, פרויקט SimSpark"], ["מפה", "גבעת נילי, עותק עבודה. המקור לא משתנה"], ["עיגון", "WGS-84: קו רוחב 32.5545, קו אורך 35.0324, גובה 115 מ'"], ["Plugins שלנו", "ScenarioCore (הליבה) ו-GeoreferencedViewer (העיגון)"], ["ממשק ו-API", "שער Web ב-Node.js בלי חבילות חיצוניות, מתאים לרשת סגורה"], ["כלי עבודה", "Claude מחובר ל-Editor דרך Unreal MCP ולתיקיות הפרויקט"], ["ריפו", "GitHub פרטי עם LFS. תוכן המפה (כ-1GB) נשמר מחוץ לריפו"]];
  rect(s, 0.6, 1.6, 12.1, 0.6, PANEL, HEX.border, "env header");
  txt(s, "רכיב", 10.3, 1.6, 2.2, 0.6, { size: 15, bold: true, color: ACC2, valign: "middle", name: "env h1" });
  txt(s, "ערך", 0.9, 1.6, 9.2, 0.6, { size: 15, bold: true, color: ACC2, valign: "middle", name: "env h2" });
  env.forEach((e, i) => {
    const y = 2.3 + i * 0.62;
    txt(s, e[0], 10.3, y, 2.2, 0.55, { size: 16, bold: true, valign: "middle", name: "env k " + i });
    txt(s, e[1], 0.9, y, 9.2, 0.55, { size: 16, color: DIM, valign: "middle", name: "env v " + i });
    s.addShape(pres.shapes.LINE, { x: 0.6, y: y + 0.58, w: 12.1, h: 0, line: { color: HEX.border, width: 0.75 }, objectName: "env rule " + i });
  });
  s.addNotes("הפרק החמישי. הנתיבים המלאים וגרסאות ה-Plugins מופיעים במסמך.");

  // 7 stages
  pres.addSection({ title: "התקדמות" });
  s = newSlide("התקדמות", "6 · שלבים ומעקב: 37 שלבים בשישה פרקים");
  const stats = [["20", "הושלמו", HEX.ok], ["7", "נכתבו, בכיול או בהצעה", HEX.warn], ["10", "לא התחילו (אחד מהם אופציה)", HEX.dim]];
  stats.forEach((st, i) => {
    const cw = 3.9, x = W - 0.6 - cw - i * (cw + 0.2);
    rect(s, x, 1.55, cw, 1.45, PANEL, HEX.border, "stat " + i);
    txt(s, st[0], x + 0.25, 1.62, cw - 0.5, 0.85, { size: 44, bold: true, color: st[2], valign: "middle", name: "stat n " + i });
    txt(s, st[1], x + 0.25, 2.45, cw - 0.5, 0.45, { size: 15, color: DIM, name: "stat l " + i });
  });
  const ch = [["שלב 1: הבסיס", "6 מתוך 6 הושלמו", HEX.ok, "שלד, ישות, שעון, ממשק, שמירה"], ["2 · תנועה ובטיחות", "6 מתוך 9", HEX.ok, "NavMesh, מכשולים, עריכת מסלול"], ["3 · API ו-Web", "4 מתוך 6", HEX.ok, "שער, מפה 2D ו-3D, רשת סגורה"], ["4 · ביזור", "2 מתוך 4", HEX.warn, "פס, רפאים, Plugin ואינטרנט"], ["5 · עיצוב הממשק", "2 מתוך 8", HEX.warn, "פאנלים, פריסות, ליטוש"], ["6 · התנהגויות", "0 מתוך 4", HEX.dim, "מנגנון, התנהגויות, חישה, לחימה"]];
  ch.forEach((c, i) => {
    const col = i % 3, row = Math.floor(i / 3), cw = 3.9, chh = 1.55, x = W - 0.6 - cw - col * (cw + 0.2), y = 3.25 + row * (chh + 0.2);
    rect(s, x, y, cw, chh, PANEL, HEX.border, "chapter " + i);
    txt(s, c[0], x + 0.25, y + 0.15, cw - 0.5, 0.45, { size: 17, bold: true, name: "chapter t " + i });
    txt(s, c[1], x + 0.25, y + 0.6, cw - 0.5, 0.35, { size: 15, bold: true, color: c[2], name: "chapter s " + i });
    txt(s, c[3], x + 0.25, y + 0.98, cw - 0.5, 0.45, { size: 14, color: DIM, name: "chapter d " + i });
  });
  s.addNotes("\"הושלמו\" כולל את 3.1 (ה-API), שמתעדכן עם השלבים. בתהליך: 2.4, 2.5, 3.5, 3.6, 4.3, 5.1, 5.3. שלב 6.4 (לחימה) הוא אופציה בסוף התכנית.");

  // 8 next
  s = newSlide("התקדמות", "מה הלאה");
  const nx = [["relayL", "4.3 · UUT דרך האינטרנט", "ממסר בשער ו-Plugin לסימולטור ה-UUT. ההצעה ממתינה לאישור, כולל ההחלטה איפה הממסר ירוץ"], ["layers", "5.4–5.5 · השלמת הממשק", "פאנל מצלמה וחיישנים, יצירת ישות וליטוש חזותי"], ["puzzle", "6.1 · מנגנון התנהגויות", "התנהגות ברירת מחדל, משימות ועדיפויות, מבוסס על המקובל בתחום מחוללי התרחישים"]];
  nx.forEach((n, i) => { const cw = 3.9, x = W - 0.6 - cw - i * (cw + 0.2); card(s, { x, y: 1.7, w: cw, h: 3.0, icon: n[0], title: n[1], sub: n[2], glow: i === 0, name: "next " + i, subSize: 15, titleSize: 17 }); });
  rect(s, 0.6, 5.05, 12.1, 1.3, PANEL, HEX.border, "decision box");
  iconDot(s, "flag", 11.95, 5.42, 0.55, BG, "decision");
  txt(s, "ההחלטה הפתוחה: איפה ירוץ הממסר בניסוי הראשון בין אתרים? מכונה בענן, השער עם הפניית פורט, או מנהרה.", 0.9, 5.05, 10.85, 1.3, { size: 17, valign: "middle", name: "decision text" });
  s.addNotes("שלושת הכיוונים הקרובים. 4.3 תלוי בהחלטה על מיקום הממסר.");

  await pres.writeFile({ fileName: "SimSpark_Overview.pptx" });
  await applyTheme("SimSpark_Overview.pptx", THEME);
  console.log("done");
}
build().catch((e) => { console.error(e); process.exit(1); });
