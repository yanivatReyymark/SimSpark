"use strict";
// Interface texts, Hebrew and English. Elements carry data-i18n (text), data-i18n-html (rich text)
// or data-i18n-title (tooltip). Numbers, coordinates, times and IDs are never translated and stay
// left-to-right. The choice is kept per browser (localStorage) and, later, in the user's layout.

(function () {
  const T = {
    "app.sub": ["Scenario Generator", "מחולל תרחישים"],
    "ws.scenario": ["Scenario", "תרחיש"],
    "ws.entities": ["Entities", "ישויות"],
    "ws.plans": ["Plans", "תכניות"],
    "ws.run": ["Run", "הרצה"],
    "ws.analysis": ["Analysis", "ניתוח"],
    "ws.settings": ["Settings", "הגדרות"],
    "top.generator": ["generator", "מחולל"],
    "top.logout": ["Log out", "יציאה"],
    "sel.routeDirty": ["Route changed, not saved", "הנתיב שונה ולא נשמר"],
    "sel.saveRoute": ["Save route", "שמירת נתיב"],
    "sel.pointWas": ["Saved position", "המיקום השמור"],
    "sel.pointNew": ["New point, not saved", "נקודה חדשה שלא נשמרה"],
    "sel.pointsRemoved": ["Points removed, not saved", "נקודות שנמחקו ולא נשמרו"],
    "files.startup": ["Load when Play starts", "טעינה אוטומטית ב-Play"],
    "files.startupTip": ["Play starts from the level as saved in Unreal; this scenario is then loaded, so entities added in it come back. Set by the last save or load.", "Play מתחיל מהרמה כפי שנשמרה ב-Unreal, ואז נטען התרחיש הזה, כך שישויות שנוספו בו חוזרות. נקבע לפי השמירה או הטעינה האחרונה."],
    "ent.copyOf": ["Add a copy of", "הוספת עותק של"],
    "ent.add": ["Add on the map", "הוספה במפה"],
    "ent.addTip": ["Then click where to put it on the map", "ואז לחיצה במפה במקום שבו תוצב"],
    "ent.clickMap": ["Click on the map where to put it", "לחצו במפה במקום שבו להציב את הישות"],
    "ent.heading": ["Start heading", "כיוון התחלתי"],
    "ent.headingTip": ["Direction it faces at the start, degrees from north clockwise. Setting it puts the entity back at its start.", "הכיוון שאליו הישות פונה בהתחלה, במעלות מהצפון עם כיוון השעון. הקביעה מחזירה את הישות לנקודת ההתחלה."],
    "ent.headingSet": ["Set", "קבע"],
    "ent.remove": ["Remove from the scenario", "הסרה מהתרחיש"],
    "ent.removeConfirm": ["Click again to remove", "לחצו שוב כדי להסיר את"],
    "ent.removedUnsaved": ["removed - not saved", "הוסרה - לא נשמר"],
    "ent.unsaved": ["Not saved", "לא נשמר"],
    "ent.nAdded": ["{n} added", "{n} נוספו"],
    "ent.nRemoved": ["{n} removed", "{n} הוסרו"],
    "ent.nRoutes": ["{n} routes changed", "{n} נתיבים שונו"],
    "sec.behavior": ["Behaviour", "התנהגות"],
    "beh.routine": ["Own behaviour", "התנהגות עצמאית"],
    "beh.routineTip": ["What it does on its own when it has no order", "מה הישות עושה מעצמה כשאין לה פקודה"],
    "beh.noRoutine": ["(follows its route)", "(נוסעת במסלול)"],
    "beh.pickPoint": ["Click the point on the map", "לחצו על הנקודה במפה"],
    "beh.cancel": ["Cancel order", "ביטול פקודה"],
    "beh.target": ["Whom", "את מי"],
    "beh.go": ["Go", "בצע"],
    "beh.back": ["Back", "חזרה"],
    "beh.moveTo": ["Move to", "סע / לך לנקודה"],
    "beh.hold": ["Hold", "עצור במקום"],
    "beh.escort": ["Escort", "ליווי"],
    "beh.shuttle": ["Shuttle on route", "הלוך ושוב במסלול"],
    "beh.roam": ["Roam around", "שיטוט באזור"],
    "sel.mobility": ["Moves as", "סוג תנועה"],
    "sel.mobilityTip": ["What kind of ground it moves on and which it prefers (road vehicle keeps to roads, off-road cuts across, a person walks anywhere)", "על איזה שטח הישות נעה ומה היא מעדיפה (רכב כביש נשאר על הכבישים, רכב שטח חוצה שטח, אדם הולך בכל מקום)"],
    "mob.road": ["Road vehicle", "רכב כביש"],
    "mob.offroad": ["Off-road vehicle", "רכב שטח"],
    "mob.foot": ["Person on foot", "אדם רגלי"],
    "sel.saveRouteTip": ["Keep the changed routes in the Unreal level (saved when Play stops); entities that are not in the level go to the scenario file", "שמירת הנתיבים ששונו בתוך הרמה של Unreal (נשמרת כשעוצרים את Play); ישויות שאינן חלק מהרמה נשמרות לקובץ התרחיש"],
    "map.src3dTip": ["3D view: drawn in the browser (WebGL) or streamed from Unreal", "תצוגת תלת-ממד: מצוירת בדפדפן (WebGL) או מוזרמת מ-Unreal"],
    "map.srcWebgl": ["WebGL", "WebGL"],
    "map.srcUnreal": ["Unreal", "Unreal"],
    "ue.off": ["The Unreal stream is not running. Press Play in Unreal (it streams automatically), or use \u2066Pixel Streaming > Stream Level Editor\u2069, then click here to try again.", "ההזרמה מ-Unreal לא פעילה. לוחצים Play ב-Unreal (ההזרמה מתחילה לבד), או בוחרים בתפריט \u2066Pixel Streaming\u2069 את \u2066Stream Level Editor\u2069, ואז לוחצים כאן כדי לנסות שוב."],
    "ue.connecting": ["Connecting to Unreal...", "מתחבר ל-Unreal..."],
    "map.toggle3dTip": ["Switch between the 2D map and the 3D view (V)", "מעבר בין מפה דו-ממדית לתלת-ממד (V)"],
    "map.pan": ["Pan", "ניווט"],
    "map.panTip": ["Drag to pan, wheel to zoom, drag a point to move it", "גרירה להזזה, גלגלת לזום, גרירת נקודה להזזתה"],
    "map.add": ["Add points", "הוספת נקודות"],
    "map.addTip": ["Click on the map to add a waypoint to the selected entity", "קליק על המפה מוסיף נקודה למסלול של הישות הנבחרת"],
    "map.fit": ["Fit", "כל המפה"],
    "map.fitTip": ["Whole map", "הצגת כל המפה"],
    "map.follow": ["Follow", "מעקב"],
    "panel.collapse": ["Collapse", "כיווץ"],
    "panel.expand": ["Expand", "הרחבה"],
    "sec.clock": ["Clock", "שעון"],
    "clock.play": ["Play", "הפעלה"],
    "clock.pause": ["Pause", "השהיה"],
    "clock.stop": ["Stop / Reset", "עצירה / איפוס"],
    "sec.entities": ["Entities", "ישויות"],
    "col.id": ["id", "ישות"],
    "col.speed": ["speed", "מהירות"],
    "col.wp": ["wp", "נקודה"],
    "col.status": ["status", "מצב"],
    "sec.selected": ["Selected", "נבחרה"],
    "sel.show": ["Show", "הצג"],
    "sel.showTip": ["Center the map on it", "מרכוז המפה עליה"],
    "sel.camera": ["Camera", "מצלמה"],
    "sel.cameraTip": ["Move the generator's camera to it", "הזזת המצלמה במחולל אליה"],
    "sel.cruise": ["cruise m/s", "מהירות שיוט מ'/ש'"],
    "sel.set": ["Set", "קבע"],
    "sel.obstacles": ["Obstacles", "מכשולים"],
    "sel.loop": ["Loop", "לולאה"],
    "sel.clearRoute": ["Clear route", "ניקוי מסלול"],
    "sel.addHint": ["Add points on the map", "הוספת נקודות במפה"],
    "sec.files": ["Scenario files", "קובצי תרחיש"],
    "files.refresh": ["Refresh", "רענון"],
    "files.load": ["Load", "טעינה"],
    "files.save": ["Save", "שמירה"],
    "future.plans": ["Editing plans for entities and groups - planned, not available yet.", "עריכת תכניות לישויות ולקבוצות - מתוכנן, עדיין לא זמין."],
    "future.analysis": ["Run analysis - planned, not available yet.", "ניתוח הרצות - מתוכנן, עדיין לא זמין."],
    "sec.display": ["Display", "תצוגה"],
    "display.blur": ["Blur behind panels", "טשטוש מאחורי הפאנלים"],
    "display.opacity": ["Panel opacity", "אטימות הפאנלים"],
    "sec.calib": ["Map calibration (admin)", "כיול המפה (מנהל)"],
    "calib.help": [null, "1. ב-Unreal, הצב ישות במקום שאפשר לזהות בתמונה ועצור את השעון. 2. בחר אותה כאן, לחץ <b>Pick</b>, ולחץ איפה שהיא <b>באמת</b> עומדת בתמונה (לא על הסמל שלה). 3. חזור על כך במקומות רחוקים זה מזה - לפחות 3 נקודות. נקודה עם שגיאה גדולה מסומנת באדום; אפשר להסיר אותה ב-x."],
    "sec.users": ["Users (admin)", "משתמשים (מנהל)"],
    "users.add": ["Add", "הוספה"],
    "sec.messages": ["Messages", "הודעות"],
    "pb.rate": ["Rate", "קצב הרצה"],
    "pb.time": ["Scenario time", "זמן תרחיש"],
    "pb.state": ["Status", "מצב"],
    "pb.faster": ["Faster (x2)", "מהר יותר (x2)"],
    "state.Running": ["Running", "רץ"],
    "state.Paused": ["Paused", "מושהה"],
    "state.Stopped": ["Stopped", "עצור"],
    "panel.undock": ["Undock (float)", "ניתוק (חלון צף)"],
    "panel.dock": ["Dock to the edge", "עגינה לקצה"],
    "panel.workspace": ["Workspace", "סביבת עבודה"],
    "peek.selected": ["Selected", "נבחרה"],
    "peek.entities": ["entities", "ישויות"],
    "peek.foreign": ["foreign", "זרות"],
    "peek.blocked": ["blocked", "חסומות"],
    "sec.layouts": ["Layouts", "פריסות תצוגה"],
    "sec.panels": ["Show / hide panels", "הצגה והסתרה של חלונות"],
    "layouts.load": ["Load", "טעינה"],
    "layouts.save": ["Save", "שמירה"],
    "layouts.saveAs": ["Save as", "שמירה בשם"],
    "layouts.rename": ["Rename", "שינוי שם"],
    "layouts.delete": ["Delete", "מחיקה"],
    "layouts.default": ["Default layout", "פריסת ברירת מחדל"],
    "layouts.namePh": ["new name", "שם חדש"],
    "layouts.current": ["(current)", "(נוכחית)"],
    "layouts.saved": ["saved", "נשמרה"],
    "layouts.loaded": ["loaded", "נטענה"],
    "layouts.deleted": ["deleted", "נמחקה"],
    "layouts.needName": ["type a name first", "צריך להקליד שם"],
    "layouts.pick": ["pick a saved layout", "צריך לבחור פריסה שמורה"],
    "layouts.offline": ["could not reach the gateway", "אין חיבור לשער"],
    "sec.selectedEntity": ["Selected entity", "ישות נבחרת"],
    "sel.next": ["Next", "הבאה"],
    "sel.nextTip": ["Select the next entity", "בחירת הישות הבאה"],
    "sel.none": ["No entity selected", "לא נבחרה ישות"],
    "sec.motion": ["Motion", "תנועה"],
    "sec.route": ["Route", "מסלול"],
    "sec.minimap": ["Mini map", "מיני מפה"],
    "sec.events": ["Event log", "לוג אירועים"],
    "info.type": ["Type", "סוג"],
    "info.status": ["Status", "מצב"],
    "info.speed": ["Speed", "מהירות"],
    "info.heading": ["Heading", "כיוון"],
    "info.position": ["Position", "מיקום"],
    "info.alt": ["Altitude", "גובה"],
    "st.blocked": ["Blocked", "חסום"],
    "st.arrived": ["Route complete", "סיים מסלול"],
    "st.moving": ["Moving", "בתנועה"],
    "st.stopped": ["Stopped", "עומד"],
    "card.close": ["Close (opens again on the next selection)", "סגירה (ייפתח שוב בבחירה הבאה)"],
    "card.follow": ["Follow", "מעקב"],
    "wp.point": ["point", "נקודה"],
    "wp.apply": ["Apply", "החל"],
    "wp.insert": ["Insert before", "הוסף לפני"],
    "wp.delete": ["Delete", "מחק"],
    "wp.pasteHint": ["Paste \"lat, lon\" into lat to fill both. Enter applies, Esc closes.", "הדבקת \"lat, lon\" בשדה lat ממלאת את שניהם. Enter מחיל, Esc סוגר."],
    "ev.all": ["All", "הכל"],
    "ev.move": ["Movement", "תנועה"],
    "ev.block": ["Blocking", "חסימות"],
    "ev.clock": ["Clock", "שעון"],
    "ev.search": ["search", "חיפוש"],
    "ev.selOnly": ["selected only", "רק הנבחרת"],
    "ev.clear": ["Clear", "ניקוי"],
    "ev.time": ["time", "זמן"],
    "ev.entity": ["entity", "ישות"],
    "ev.type": ["event", "אירוע"],
    "ev.details": ["details", "פרטים"],
    "ev.none": ["No events yet", "אין עדיין אירועים"],
    "ev.count": ["events", "אירועים"],
    "ev.warnings": ["blocked", "חסימות"],
    "evt.WaypointReached": ["Waypoint reached", "הגעה לנקודה"],
    "evt.RouteComplete": ["Route complete", "סיום מסלול"],
    "evt.Blocked": ["Blocked", "חסימה"],
    "evt.Unblocked": ["Unblocked", "שחרור חסימה"],
    "evt.ClockChanged": ["Clock", "שעון"],
    "files.note": ["Saving keeps the entities added or removed and the changed routes; loading the file brings them back.", "השמירה שומרת ישויות שנוספו או הוסרו ונתיבים ששונו; טעינת הקובץ מחזירה אותם."],
    "files.current": ["Scenario", "תרחיש"],
    "display.card": ["Entity card", "כרטיס ישות"],
    "display.peek": ["Layouts, panels, blur and opacity", "פריסות, חלונות, טשטוש ואטימות"],
    "pb.slower": ["Slower (/2)", "לאט יותר (‎/2)"],
    "v3d.help": [null, "קליק: תפיסת העכבר (Esc משחרר) · גרירה ימנית: מבט · <b>WASD</b> תנועה · <b>Space/E</b> למעלה · <b>C/Q</b> למטה · <b>Shift</b> מהיר · גלגלת: מהירות · <b>F</b> טיסה לנבחרת · <b>G</b> מעקב · גרירת נקודה מזיזה אותה, לחצן ימני פותח תפריט"],
    "gen.connected": ["connected", "מחובר"],
    "gen.disconnected": ["disconnected", "מנותק"],
    "gen.gateway offline": ["gateway offline", "השער לא זמין"],
  };

  const originals = new WeakMap(); // element -> English text found in the page
  let lang = "he";
  try { lang = localStorage.getItem("simspark.lang") || "he"; } catch (e) { /* storage off */ }

  function t(key, fallback) {
    const row = T[key];
    if (!row) return fallback !== undefined ? fallback : key;
    const v = lang === "he" ? row[1] : row[0];
    return v == null ? (fallback !== undefined ? fallback : row[0]) : v;
  }

  function apply(root = document) {
    document.documentElement.lang = lang;
    document.body.classList.toggle("rtl", lang === "he");
    root.querySelectorAll("[data-i18n]").forEach((el) => {
      if (!originals.has(el)) originals.set(el, el.textContent);
      el.textContent = t(el.dataset.i18n, originals.get(el));
    });
    root.querySelectorAll("[data-i18n-html]").forEach((el) => {
      if (!originals.has(el)) originals.set(el, el.innerHTML);
      const v = lang === "he" ? (T[el.dataset.i18nHtml] || [])[1] : null;
      el.innerHTML = v || originals.get(el);
    });
    root.querySelectorAll("[data-i18n-ph]").forEach((el) => {
      if (!el.dataset.phEn) el.dataset.phEn = el.placeholder;
      el.placeholder = t(el.dataset.i18nPh, el.dataset.phEn);
    });
    root.querySelectorAll("[data-i18n-title]").forEach((el) => {
      if (!el.dataset.titleEn) el.dataset.titleEn = el.title;
      el.title = t(el.dataset.i18nTitle, el.dataset.titleEn);
    });
    window.dispatchEvent(new CustomEvent("simspark:lang", { detail: lang }));
  }

  function setLang(next) {
    lang = next === "en" ? "en" : "he";
    try { localStorage.setItem("simspark.lang", lang); } catch (e) { /* storage off */ }
    apply();
  }

  window.I18N = { t, apply, setLang, get lang() { return lang; } };
})();
