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


const APPX = "נספח: ארכיטקטורת ניהול תרחיש מבוזר";
async function appendix() {
  pres.addSection({ title: APPX });
  let s = pres.addSlide({ masterName: "SS_TITLE", sectionTitle: APPX });
  s.addText("נספח: ארכיטקטורת ניהול תרחיש מבוזר", { placeholder: "title" });
  s.addText("המחולל, סימולטורי ה-UUT וממסר הסנכרון באינטרנט: פרוטוקול, זמן, אבטחה, Plugin וסדר עבודה", { placeholder: "body" });
  s.addNotes("נספח: השקפים של מצגת הארכיטקטורה (SimSpark_Architecture), מאוחדים לתוך הסקירה.");
  // 2 big picture
  s = newSlide(APPX, "התמונה הכוללת", "כל המשתתפים מתחברים החוצה לממסר אחד. אף מחשב לא צריך לפתוח פורט נכנס, מלבד הממסר.");
  card(s, { x: 10.45, y: 1.75, w: 2.3, h: 1.1, icon: "globe", title: "מפעילים", sub: "דפדפן · 2D / 3D", name: "browsers", subSize: 12 });
  card(s, { x: 10.45, y: 3.35, w: 2.3, h: 1.55, icon: "server", title: "שער SimSpark", sub: "משתמשים, תרחישים, מפות, פריסות", name: "gateway", subSize: 12 });
  card(s, { x: 5.95, y: 1.75, w: 3.1, h: 1.1, icon: "cubes", title: "המחולל (Unreal)", sub: "ישויות, מסלולים, NavMesh", name: "generator", subSize: 12 });
  card(s, { x: 5.55, y: 3.35, w: 3.9, h: 1.55, icon: "relay", title: "Sync Relay", sub: "חדר לכל מפגש · אימות · בעלות · פיזור · מטמון מצב", glow: true, name: "relay", subSize: 12 });
  card(s, { x: 0.6, y: 1.75, w: 3.3, h: 1.1, icon: "robot", title: "סימולטור UUT מרוחק", sub: "Unreal + SimSparkLink", name: "uut", subSize: 12 });
  card(s, { x: 0.6, y: 3.35, w: 3.3, h: 1.55, icon: "tools", title: "כלים", sub: "מוניטור · מקליט · משתתף מדומה", name: "tools", subSize: 12 });
  card(s, { x: 5.55, y: 5.45, w: 3.9, h: 1.15, icon: "lan", title: "גשר אתר (LAN)", sub: "multicast של אתר שלם ← → מפגש באינטרנט", name: "site bridge", subSize: 12 });
  card(s, { x: 0.6, y: 5.45, w: 3.3, h: 1.15, icon: "plug", title: "גשרים בהמשך", sub: "ROS 2 · DIS / HLA · Simulink · Maestro", dashed: true, name: "future bridges", subSize: 12 });
  // connectors
  line(s, 11.6, 2.85, 11.6, 3.35, { color: HEX.dim, end: true, name: "https" });
  label(s, "HTTPS", 11.7, 2.95, 0.9, { align: "right", size: 10 });
  line(s, 10.45, 3.6, 9.05, 2.6, { color: HEX.dim, begin: true, end: true, name: "control ws" });
  label(s, "שליטה WS", 9.35, 2.75, 1.1, { size: 10 });
  line(s, 10.45, 4.15, 9.45, 4.15, { color: HEX.dim, begin: true, end: true, name: "tokens" });
  label(s, "אסימונים", 9.45, 4.2, 1.0, { size: 10 });
  line(s, 7.5, 2.85, 7.5, 3.35, { begin: true, end: true, name: "gen sync" });
  line(s, 3.9, 2.4, 5.55, 3.6, { begin: true, end: true, name: "uut sync" });
  label(s, "wss:// 443", 4.0, 2.7, 1.3, { color: HEX.accent2, size: 11, bold: true });
  line(s, 3.9, 4.15, 5.55, 4.15, { begin: true, end: true, name: "tools sync" });
  line(s, 7.5, 4.9, 7.5, 5.45, { begin: true, end: true, name: "bridge sync" });
  line(s, 3.9, 5.9, 5.55, 4.7, { begin: true, end: true, dash: true, color: HEX.dim, name: "future sync" });
  // legend
  s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x: 10.45, y: 5.45, w: 2.3, h: 1.15, rectRadius: 0.08, fill: { color: BG }, line: { color: HEX.border, width: 1 }, objectName: "legend box" });
  line(s, 12.45, 5.7, 12.0, 5.7, { name: "legend sync" }); label(s, "סנכרון", 10.6, 5.55, 1.3, { align: "right", size: 11 });
  line(s, 12.45, 6.0, 12.0, 6.0, { color: HEX.dim, name: "legend ctl" }); label(s, "שליטה ו-HTTPS", 10.6, 5.85, 1.3, { align: "right", size: 11 });
  line(s, 12.45, 6.3, 12.0, 6.3, { color: HEX.dim, dash: true, name: "legend future" }); label(s, "בהמשך", 10.6, 6.15, 1.3, { align: "right", size: 11 });

  // 3 roles
  s = newSlide(APPX, "מי עושה מה", "כל רכיב אחראי לדבר אחד. הממסר לא מסמלץ, והסימולטורים לא מכירים זה את זה.");
  const roles = [
    ["globe", "ממשק ה-Web", ["עריכת תרחיש ומסלולים", "צפייה ב-2D וב-3D", "לוג אירועים ושעון הרצה"]],
    ["server", "שער SimSpark", ["משתמשים, תפקידים והרשאות", "תרחישים, מפות ופריסות", "מנפיק אסימוני הצטרפות"]],
    ["relayL", "Sync Relay", ["חדר לכל מפגש", "אוכף בעלות על ישויות", "שומר מצב אחרון למצטרף מאוחר"]],
    ["cubes", "המחולל (Unreal)", ["מריץ את ישויות התרחיש", "בעל השעון של המפגש", "רוחות רפאים עם התנגשות"]],
    ["robot", "סימולטור UUT", ["מפרסם את ה-UUT עצמו", "רואה את רכבי המחולל", "ה-Plugin בלבד, בלי שינוי בליבה"]],
    ["tools", "כלים", ["מוניטור ומשתתף מדומה", "הקלטה וניגון (בהמשך)", "בדיקות אוטומטיות"]],
  ];
  roles.forEach((r, i) => {
    const col = i % 3, row = Math.floor(i / 3);
    const cw = 3.85, ch = 2.05, gx = 0.28, gy = 0.4;
    const x = W - 0.6 - cw - col * (cw + gx), y = 1.75 + row * (ch + gy);
    card(s, { x, y, w: cw, h: ch, icon: r[0], title: r[1], sub: r[2], glow: r[1] === "Sync Relay", name: r[1], subSize: 14 });
  });

  // 4 protocol stack
  s = newSlide(APPX, "ארבע שכבות, גוף ההודעות לא משתנה", "ב-v2 מתווספות דרך העברה שעוברת באינטרנט ושכבת מפגש. ההודעות של v1 עוברות כמו שהן.");
  const layers = [
    ["4", "יישום", "EntityState · EntityInfo · ClockSync · Event · Command · EntityRemove · Heartbeat", "כמו ב-v1", OK],
    ["3", "מפגש", "Join · Welcome + snapshot · Ping / Pong · Ownership · Participant · Leave", "חדש", ACC2],
    ["2", "מסגור", "כל מסגרת WebSocket בינארית היא מנה של הודעות, ונארזת כל 16 ms", "חדש", ACC2],
    ["1", "העברה", "שלב א': WSS על פורט 443 · שלב ב' (לפי מדידה): UDP למצב בלבד · ברשת מקומית: multicast", "חדש", ACC2],
  ];
  layers.forEach((L, i) => {
    const y = 1.8 + i * 1.18, h = 1.0;
    s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x: 0.6, y, w: 12.1, h, rectRadius: 0.08, fill: { color: PANEL }, line: { color: HEX.border, width: 1 }, objectName: "layer " + L[1] });
    s.addShape(pres.shapes.OVAL, { x: 12.0, y: y + 0.22, w: 0.56, h: 0.56, fill: { color: L[4] }, line: { color: L[4], width: 1 }, objectName: "layer num " + L[0] });
    s.addText(L[0], { x: 12.0, y: y + 0.22, w: 0.56, h: 0.56, fontSize: 18, bold: true, color: BG, align: "center", valign: "middle", margin: 0, isTextBox: true, objectName: "layer digit " + L[0] });
    s.addText(L[1], { x: 10.2, y, w: 1.65, h, fontSize: 20, bold: true, color: TXT, valign: "middle", margin: 0, isTextBox: true, objectName: "layer name " + L[1], ...RTL });
    s.addText(L[2], { x: 2.1, y, w: 8.0, h, fontSize: 15, color: TXT, valign: "middle", margin: 0, isTextBox: true, objectName: "layer content " + L[1], ...RTL });
    s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x: 0.8, y: y + 0.3, w: 1.1, h: 0.4, rectRadius: 0.2, fill: { color: BG }, line: { color: L[4], width: 1 }, objectName: "layer tag " + L[1] });
    s.addText(L[3], { x: 0.8, y: y + 0.3, w: 1.1, h: 0.4, fontSize: 12, color: L[4] === OK ? HEX.ok : HEX.accent2, align: "center", valign: "middle", margin: 0, isTextBox: true, rtlMode: true, objectName: "layer tag text " + L[1] });
  });

  // 5 session lifecycle
  s = newSlide(APPX, "חיי מפגש", "חיבור יוצא אחד, ואחריו הכול זורם. נפילה קצרה לא מאבדת את הישויות.");
  const steps = [
    ["signin", "חיבור", "wss://host/sync\nTLS על פורט 443"],
    ["lock", "Join", "אסימון, תפקיד\nוישויות מבוקשות"],
    ["db", "Welcome", "+ snapshot של כל\nהישויות והשעון"],
    ["clock", "Ping / Pong", "הפרש שעון ו-RTT\nכל 2 שניות"],
    ["sync", "זרימה", "מצב, אירועים ופקודות\nדרך הממסר"],
    ["route", "חזרה / יציאה", "resume תוך 30 s\nאו Leave מסודר"],
  ];
  const sw = 1.75, sg = 0.32, y0 = 2.35;
  steps.forEach((st, i) => {
    const x = W - 0.6 - sw - i * (sw + sg);
    card(s, { x, y: y0, w: sw, h: 2.6, name: "step " + st[1] });
    iconDot(s, st[0], x + sw / 2 - 0.35, y0 + 0.25, 0.7, i === 4 ? ACC : BG, "step " + st[1]);
    s.addText(String(i + 1), { x: x + 0.1, y: y0 + 0.1, w: 0.4, h: 0.4, fontSize: 14, bold: true, color: ACC2, margin: 0, isTextBox: true, objectName: "step num " + i });
    s.addText(st[1], { x: x + 0.1, y: y0 + 1.05, w: sw - 0.2, h: 0.45, fontSize: 16, bold: true, color: TXT, align: "center", valign: "middle", margin: 0, isTextBox: true, rtlMode: true, objectName: "step title " + i });
    s.addText(st[2], { x: x + 0.1, y: y0 + 1.55, w: sw - 0.2, h: 0.9, fontSize: 13, color: DIM, align: "center", valign: "top", margin: 0, isTextBox: true, rtlMode: true, objectName: "step text " + i });
    if (i < steps.length - 1) line(s, x, y0 + 1.3, x - sg, y0 + 1.3, { end: true, name: "step arrow " + i });
  });
  s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x: 0.6, y: 5.45, w: 12.1, h: 1.15, rectRadius: 0.08, fill: { color: PANEL }, line: { color: HEX.border, width: 1 }, objectName: "lifecycle note" });
  iconDot(s, "shield", 12.0, 5.75, 0.55, BG, "lifecycle note");
  s.addText("הממסר דורס את מזהה השולח בזהות שאישר ב-Join, וזורק מצב של ישות שלא בבעלות השולח. מצטרף מאוחר מקבל מיד את המצב העדכני של כל הישויות.", { x: 0.9, y: 5.55, w: 10.9, h: 0.95, fontSize: 14, color: TXT, valign: "middle", margin: 0, isTextBox: true, objectName: "lifecycle note text", ...RTL });

  // 6 journey of one update
  s = newSlide(APPX, "מסלול של עדכון אחד", "מה קורה מהרגע שה-UUT זז ועד שרכב של המחולל עוצר מולו");
  const j = [
    ["robot", "UUT זז", "ה-Plugin מפעיל DR על מה שנשלח: שולח רק בסטייה של 0.3 m או 2°"],
    ["relayL", "הממסר", "בודק בעלות, מפזר. בעומס: \"האחרון מנצח\" למצב בלבד"],
    ["clock", "חיזוי במקבל", "גיל לפי זמן ההודעה בשעון המפגש, כולל השהיית הרשת"],
    ["car", "רוח רפאים", "קופסת התנגשות בגודל ה-UUT, במיקום החזוי"],
    ["stop", "עצירה", "הרכב עוצר במרחק מרווח + v·RTT/2, ומדווח Blocked"],
    ["list", "Web", "אירוע בלוג וסימון אדום במפה"],
  ];
  const jw = 1.82, jg = 0.24, jy = 1.95;
  j.forEach((st, i) => {
    const x = W - 0.6 - jw - i * (jw + jg);
    const hl = i === 2;
    card(s, { x, y: jy, w: jw, h: 3.0, glow: hl, name: "journey " + st[1] });
    iconDot(s, st[0], x + jw / 2 - 0.35, jy + 0.3, 0.7, hl ? ACC : BG, "journey " + st[1]);
    s.addText(st[1], { x: x + 0.1, y: jy + 1.15, w: jw - 0.2, h: 0.45, fontSize: 16, bold: true, color: TXT, align: "center", valign: "middle", margin: 0, isTextBox: true, rtlMode: true, objectName: "journey title " + i });
    s.addText(st[2], { x: x + 0.15, y: jy + 1.7, w: jw - 0.3, h: 1.55, fontSize: 13, color: DIM, align: "right", valign: "top", margin: 0, isTextBox: true, rtlMode: true, objectName: "journey text " + i });
    if (i < j.length - 1) line(s, x, jy + 1.37, x - jg, jy + 1.37, { end: true, name: "journey arrow " + i });
  });
  const stats = [["≤ RTT/2", "דיוק Play / Stop"], ["30 Hz", "מקסימום במצב קרבה"], ["0.3 m · 2°", "סף שליחה (DR)"], ["~80 kB/s", "מקרה קיצון, 20 ישויות"]];
  stats.forEach((st, i) => {
    const sw2 = 2.85, x = W - 0.6 - sw2 - i * (sw2 + 0.23);
    s.addText(st[0], { x, y: 5.3, w: sw2, h: 0.65, fontSize: 30, bold: true, color: ACC2, align: "center", valign: "middle", margin: 0, isTextBox: true, objectName: "stat " + i });
    s.addText(st[1], { x, y: 5.95, w: sw2, h: 0.35, fontSize: 13, color: DIM, align: "center", margin: 0, isTextBox: true, rtlMode: true, objectName: "stat label " + i });
  });

  // 7 time
  s = newSlide(APPX, "זמן אחד לכל המפגש", "שעון הקיר של הממסר הוא שעון המפגש. כל משתתף מודד את ההפרש שלו ממנו.");
  card(s, { x: 6.85, y: 1.8, w: 5.85, h: 2.35, icon: "clock", title: "מדידת הפרש שעון (Ping / Pong)", sub: ["offset = ((t1 − t0) + (t2 − t3)) / 2", "RTT = (t3 − t0) − (t2 − t1)", "מ-8 הדגימות האחרונות: זו עם ה-RTT הנמוך ביותר"], name: "offset", subSize: 14 });
  card(s, { x: 0.6, y: 1.8, w: 5.95, h: 2.35, icon: "flag", title: "ClockSync בשעון המפגש", sub: ["המאסטר (המחולל) ממיר את ה-epoch לשעון המפגש", "כל מקבל ממיר לשעון שלו", "Play ו-Stop אצל כולם באותו רגע (צעד 4.4)"], name: "clocksync", subSize: 14 });
  card(s, { x: 6.85, y: 4.4, w: 5.85, h: 2.2, icon: "route", title: "חיזוי לפי זמן ההודעה", sub: ["גיל = simNow מקומי − simTime של ההודעה", "ההשהיה ברשת נכנסת לחיזוי", "בהשהיה (Paused) הגיל לא גדל"], name: "prediction", subSize: 14 });
  card(s, { x: 0.6, y: 4.4, w: 5.95, h: 2.2, icon: "stop", title: "מרווח בטיחות שגדל עם ההשהיה", sub: ["StopMargin + v_rel × (RTT/2 + 0.1 s)", "השהיה לא הופכת עצירה להתנגשות"], name: "margin", subSize: 14 });

  // 8 security and hosting
  s = newSlide(APPX, "איפה הממסר רץ, ואיך הוא מוגן", "שלוש אפשרויות אירוח. בכולן רק הממסר מקבל חיבורים נכנסים.");
  const host = [
    ["cloud", "A. מכונה בענן", ["מומלץ לניסוי בין אתרים", "כתובת ציבורית, דומיין", "תעודת Let's Encrypt"], true],
    ["home", "B. השער אצלך", ["כשיש שליטה על הנתב", "הפניית 443 ל-8443", "DNS ותעודה תקפה"], false],
    ["tunnel", "C. מנהרה", ["בלי כתובת ציבורית", "סוכן מנהרה ליד השער", "תומך ב-WebSocket"], false],
  ];
  host.forEach((h, i) => {
    const cw = 3.9, x = W - 0.6 - cw - i * (cw + 0.2);
    card(s, { x, y: 1.75, w: cw, h: 2.15, icon: h[0], title: h[1], sub: h[2], glow: h[3], name: "host " + i, subSize: 14 });
  });
  const sec = [["lock", "TLS חובה", "wss:// בלבד, אין מצב לא מוצפן"], ["signin", "אסימון הצטרפות", "מהשער: משתמש, תפקיד, מפגש, ישויות, תוקף"], ["shield", "אכיפה בממסר", "בעלות, פקודות רק למחולל, הגבלת קצב"], ["eye", "מזהה ייחודי", "ישות כפולה נדחית עם סיבה ברורה"]];
  sec.forEach((r, i) => {
    const cw = 2.9, x = W - 0.6 - cw - i * (cw + 0.17);
    card(s, { x, y: 4.35, w: cw, h: 1.75, icon: r[0], title: r[1], sub: r[2], name: "sec " + i, subSize: 13, titleSize: 15 });
  });

  // 9 plugin
  s = newSlide(APPX, "SimSparkLink: ה-Plugin לסימולטור ה-UUT", "חלק הסנכרון של ScenarioCore, בלי המחולל. שלושה צעדים בסימולטור, בלי לגעת בליבה שלו.");
  s.addShape(pres.shapes.ROUNDED_RECTANGLE, { x: 4.6, y: 1.75, w: 8.1, h: 4.85, rectRadius: 0.1, fill: { color: BG }, line: { color: HEX.foreign, width: 1.5, dashType: "dash" }, objectName: "uut project" });
  s.addText("פרויקט ה-UUT (Unreal)", { x: 4.8, y: 1.85, w: 7.7, h: 0.4, fontSize: 15, bold: true, color: FOR, margin: 0, isTextBox: true, objectName: "uut project title", ...RTL });
  const parts = [
    ["sync", "SyncSubsystem", "שליחה לפי DR, קבלה, חיזוי"],
    ["relayL", "ISyncTransport", "Multicast ברשת · Relay באינטרנט"],
    ["robot", "SyncedEntityComponent", "על ה-Pawn של ה-UUT: מצב וגוף"],
    ["car", "GhostActor", "רכבי המחולל, עם התנגשות"],
  ];
  parts.forEach((p, i) => {
    const col = i % 2, row = Math.floor(i / 2), cw = 3.75, ch = 1.75;
    const x = 12.5 - cw - col * (cw + 0.2), y = 2.4 + row * (ch + 0.2);
    card(s, { x, y, w: cw, h: ch, icon: p[0], title: p[1], sub: p[2], name: "part " + p[1], subSize: 13, titleSize: 15, fill: PANEL });
  });
  const how = [["1", "להעתיק את ה-Plugin"], ["2", "לשים את ה-component על הרכב"], ["3", "למלא כתובת ממסר ואסימון"]];
  s.addText("מה עושים בסימולטור", { x: 0.6, y: 1.75, w: 3.7, h: 0.45, fontSize: 18, bold: true, color: TXT, margin: 0, isTextBox: true, objectName: "how title", ...RTL });
  how.forEach((h, i) => {
    const y = 2.4 + i * 0.95;
    s.addShape(pres.shapes.OVAL, { x: 3.75, y, w: 0.55, h: 0.55, fill: { color: ACC }, line: { color: HEX.accent, width: 1 }, objectName: "how num " + i });
    s.addText(h[0], { x: 3.75, y, w: 0.55, h: 0.55, fontSize: 16, bold: true, color: BG, align: "center", valign: "middle", margin: 0, isTextBox: true, objectName: "how digit " + i });
    s.addText(h[1], { x: 0.6, y, w: 3.0, h: 0.55, fontSize: 15, color: TXT, valign: "middle", margin: 0, isTextBox: true, objectName: "how text " + i, ...RTL });
  });
  s.addText([
    { text: "Transport=Relay", options: { breakLine: true } },
    { text: "RelayUrl=wss://…/sync", options: { breakLine: true } },
    { text: "JoinToken=…", options: { breakLine: true } },
    { text: "Session=scenario_01" },
  ], { x: 0.6, y: 5.25, w: 3.7, h: 1.35, fontSize: 12, fontFace: "Courier New", color: ACC2, fill: { color: PANEL }, margin: 0.12, isTextBox: true, valign: "middle", align: "left", objectName: "ini sample" });

  // 10 roadmap
  s = newSlide(APPX, "סדר העבודה", "קודם מחברים UUT של Unreal דרך האינטרנט. הגשרים לעולמות אחרים באים אחר כך, כמתאמים בקצה הממסר.");
  const rm = [
    ["4.3 א", "ממסר בשער", "/sync, חדרים, Join, snapshot, Ping", true],
    ["4.3 ב", "Relay במחולל", "ISyncTransport במחולל", true],
    ["4.3 ג", "SimSparkLink", "Plugin + בדיקה בפרויקט ריק", true],
    ["4.3 ד", "הדמיית אינטרנט", "100 ms ± 30, ואז בין אתרים", true],
    ["4.4", "שעון משותף", "Play ו-Stop מתואמים", true],
    ["בהמשך", "גשרים", "ROS 2 · DIS / HLA · Simulink · Maestro", false],
  ];
  const tw = 1.85, tg = 0.2, ty = 3.3;
  line(s, W - 0.6, ty, 0.6, ty, { color: HEX.border, width: 3, name: "timeline" });
  rm.forEach((r, i) => {
    const x = W - 0.6 - tw - i * (tw + tg), cx2 = x + tw / 2;
    s.addShape(pres.shapes.OVAL, { x: cx2 - 0.17, y: ty - 0.17, w: 0.34, h: 0.34, fill: { color: r[3] ? ACC : BG }, line: { color: r[3] ? HEX.accent : HEX.dim, width: 2, dashType: r[3] ? "solid" : "dash" }, objectName: "milestone " + i });
    s.addText(r[0], { x, y: 2.3, w: tw, h: 0.5, fontSize: 18, bold: true, color: r[3] ? ACC2 : DIM, align: "center", valign: "middle", margin: 0, isTextBox: true, rtlMode: true, objectName: "milestone id " + i });
    card(s, { x, y: 3.85, w: tw, h: 1.7, name: "milestone card " + i, dashed: !r[3] });
    s.addText(r[1], { x: x + 0.1, y: 3.95, w: tw - 0.2, h: 0.5, fontSize: 15, bold: true, color: TXT, align: "center", valign: "middle", margin: 0, isTextBox: true, rtlMode: true, objectName: "milestone title " + i });
    s.addText(r[2], { x: x + 0.12, y: 4.5, w: tw - 0.24, h: 1.0, fontSize: 13, color: DIM, align: "center", valign: "top", margin: 0, isTextBox: true, rtlMode: true, objectName: "milestone text " + i });
  });
  s.addText("פירוט מלא: Docs/SyncBus_Internet.md", { x: 0.6, y: 5.9, w: 12.1, h: 0.35, fontSize: 13, color: DIM, margin: 0, isTextBox: true, objectName: "doc ref", ...RTL });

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

  await appendix();

  await pres.writeFile({ fileName: "SimSpark_Overview.pptx" });
  await applyTheme("SimSpark_Overview.pptx", THEME);
  console.log("done");
}
build().catch((e) => { console.error(e); process.exit(1); });
