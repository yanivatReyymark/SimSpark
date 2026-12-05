# SimSpark — הגדרת ה-API והפרוטוקול (צעד 3.1)

גרסה 0.6 (טיוטה) · 22.11.2026

המסמך מגדיר שתי שכבות תקשורת שמשתמשות באותן רשומות:

| שכבה | מי מדבר | תעבורה | קצב | שלב |
|---|---|---|---|---|
| **Scenario API** | מחולל ⇄ שער Web ⇄ דפדפנים | WebSocket, JSON | 10 הרץ | 3 |
| **Sync Bus** | מחולל ⇄ סימולטורי UUT ⇄ אורקסטרטור / מקליט | UDP ברשת המקומית | 60 הרץ ומעלה | 4 |

העיקרון: רשומה אחת לכל דבר (מצב ישות, שעון, אירוע). ה-API מוסיף פקודות ותפקידים. הפס מוסיף בעלות, קצבים ו-Dead Reckoning.

---

## 1. מוסכמות

| נושא | הגדרה |
|---|---|
| מיקום | WGS-84: `lat`, `lon` במעלות עשרוניות (7 ספרות ≈ 1 ס"מ) |
| גובה | `alt` במטרים, באותו datum של ה-GeoreferenceActor של המפה (גבעת נילי: מקור 115.0 מ'). **פתוח:** MSL או HAE (ראו סעיף 7) |
| כיוון | `headingDeg`: מצפן, 0 = צפון, עם כיוון השעון, 0–360. `pitchDeg`, `rollDeg`: חיובי = אף למעלה / צד ימין למטה |
| מהירות | `speedMps` גודל, m/s. וקטור מהירות `velEnu` = ‏[מזרח, צפון, מעלה] במ'/ש' |
| מסגרת מקומית | ENU משיק לנקודת העיגון של התרחיש (`georeference` בקובץ התרחיש). כל המרה ל-Unreal: X = מזרח, Y = ‑צפון, Z = מעלה, בס"מ |
| זמן | `simTime`: שניות (double) מתחילת התרחיש, שעון המחולל. `wallMs`: UTC, מילישניות מ-epoch, לצורכי לוג ומדידת השהיה בלבד |
| מזהים | `entityId`: מחרוזת ייחודית בתרחיש (`Car_01`). `participantId`: מחרוזת ייחודית לתוכנה (`generator`, `uut-ugv1`, `orchestrator`, `recorder`, `gateway`) |
| גרסה | כל הודעה נושאת `v` (מספר שלם). שינוי לא תואם מעלה את `v` |

---

## 2. רשומות משותפות

### 2.1 EntityState

מצב ישות בנקודת זמן. בקוד: `FScenarioEntityState` (ירחב בהתאם).

```json
{
  "entityId": "Car_01",
  "entityType": "GroundVehicle",
  "ownerId": "generator",
  "seq": 1842,
  "simTime": 30.716,
  "lat": 32.5541234, "lon": 35.0329876, "alt": 118.4,
  "headingDeg": 87.5, "pitchDeg": -1.2, "rollDeg": 0.4,
  "speedMps": 7.9,
  "velEnu": [7.89, 0.34, -0.05],
  "dr": "FVW",
  "route": { "index": 2, "count": 4, "complete": false },
  "motion": { "blocked": false, "blockedBy": "", "obstacleM": 12.3, "pathStatus": "NavMesh path: 6 pts, 54 m" }
}
```

| שדה | חובה | הערה |
|---|---|---|
| `entityId`, `entityType`, `ownerId`, `seq`, `simTime`, `lat`, `lon`, `alt`, `headingDeg`, `speedMps` | כן | הבסיס שכל משתתף מבין |
| `pitchDeg`, `rollDeg`, `velEnu`, `dr` | בפס: כן. ב-API: רשות | נדרשים ל-Dead Reckoning ולגוסטים |
| `route`, `motion` | רשות | מידע של המחולל לממשק. סימולטורי UUT לא חייבים לשלוח. `motion` כולל גם `cruiseMps`, `usePathPlanning`, `avoidObstacles`, `loopRoute` |
| `geoValid` | רשות | false אם אין עיגון במפה |

`seq` עולה בכל שליחה של אותה ישות. מקבל שמקבל `seq` קטן או שווה לאחרון שראה, מתעלם.

### 2.2 ClockState

```json
{ "state": "Running", "simTime": 30.716, "timeScale": 1.0, "fixedStepHz": 60, "masterId": "generator", "epochWallMs": 1795290000000 }
```

`state` ∈ `Stopped`, `Running`, `Paused`. `masterId` הוא בעל השעון (בשלב 3: המחולל; בשלב 4 אפשר להעביר לאורקסטרטור). `epochWallMs` = הזמן האמיתי שבו `simTime` היה 0 בקצב 1 (מתעדכן אחרי Pause ושינוי קצב), כדי שכל משתתף יחשב `simTime` מקומית בין עדכונים.

### 2.3 Event

```json
{ "eventId": "e-000317", "type": "RouteComplete", "simTime": 95.2, "sourceId": "generator", "entityId": "Car_02", "data": {} }
```

סוגים בשלב הראשון: `EntityCreated`, `EntityRemoved`, `RouteComplete`, `WaypointReached`, `Blocked`, `Unblocked`, `ScenarioLoaded`, `ClockChanged`. סוג לא מוכר נשמר ומועבר, לא נזרק.

### 2.4 ScenarioDoc

הפורמט הקיים `ScenarioForge/1` (קובץ ב-`Saved/Scenarios`) הוא הרשומה של תרחיש שלם: `georeference`, `clock`, ולכל ישות: `id`, `type`, `actor`, פרמטרי תנועה (`speedMps`, `turnRateDegPerSec`, `arrivalRadiusM`, `alignToTerrain`, `loopRoute`, `avoidObstacles`, `usePathPlanning`, `stepHeightCm`, `maxSlopeDeg`, `stopMarginM`, `brakeDecelMps2`, `accelMps2`), `start {lat, lon, alt, headingDeg}` ו-`route [{lat, lon}]`. ה-API משתמש בו כמו שהוא לשמירה, טעינה והעברת תרחיש.

---

## 3. Scenario API (WebSocket)

### 3.1 חיבור

- הדפדפן מתחבר רק לשער (`wss://<server>/api`). השער מתחבר למחולל (`ws://<generator>:7780/scenario`), ברשת הפנימית בלבד.
- כל הודעה היא אובייקט JSON עם מעטפת:

```json
{ "v": 1, "type": "<type>", "id": "c-42", "ts": 1795290000123, "body": { } }
```

`id` מגיע מהלקוח בפקודות, וחוזר ב-`ack` או ב-`error` של אותה פקודה.

**מימוש (צעד 3.2):** `UScenarioApiSubsystem` ב-ScenarioCore. נפתח אוטומטית ב-Play (Game / PIE) על פורט 7780, כל path מתקבל. הגדרות ב-`DefaultGame.ini`:

```ini
[/Script/ScenarioCore.ScenarioApi]
Port=7780
OperatorToken=        ; ריק: כל לקוח יכול לבקש כל תפקיד (פיתוח בלבד)
```

או בשורת הפקודה: `-ScenarioApiPort=`, `-ScenarioApiToken=`, `-ScenarioApiOff`. GET רגיל (בלי WebSocket) מחזיר שורת טקסט, לבדיקה מהדפדפן. לקוח בדיקה: `Tools/ScenarioApiTest.html`.

### 3.2 שרת → לקוח

| type | מתי | body |
|---|---|---|
| `welcome` | אחרי `hello` מוצלח | `participantId`, `role`, `apiVersion`, `scenario` (ScenarioDoc), `clock`, `entities` (EntityState[]), `scenarios` (שמות קבצים) |
| `state` | 10 הרץ בזמן ריצה, 1 הרץ בעצירה, ומיד אחרי פקודה | `clock`, `entities` (בגרסה זו תמיד כל הישויות; שליחת שינויים בלבד כשיהיו הרבה ישויות) |
| `event` | כשקורה | Event |
| `scenario` | אחרי טעינה או שינוי מבנה (ישות נוספה, מסלול השתנה) | ScenarioDoc מלא |
| `ack` / `error` | תשובה לפקודה | `ack`: `command` ותוצאה אם יש (`scenarios`, `message`). `error`: `code` (`bad_json`, `not_ready`, `bad_role`, `unauthorized`, `forbidden`, `bad_request`), `message` |

### 3.3 לקוח → שרת

| type | body | תפקיד מינימלי |
|---|---|---|
| `hello` | `role`, `token` (מהשער), `client` | כולם |
| `clock.play` / `clock.pause` / `clock.stop` | — | operator |
| `clock.setTimeScale` | `timeScale` (0.125–16) | operator |
| `entity.setMotion` | `entityId`, וכל שילוב של `speedMps`, `usePathPlanning`, `avoidObstacles`, `loopRoute` | operator |
| `entity.setStartPose` | `entityId`, `lat`, `lon`, `headingDeg` | operator |
| `route.set` | `entityId`, `route` [{lat, lon}] | operator |
| `route.add` | `entityId`, `lat`, `lon`, `index` (רשות, מבוסס 0, ברירת מחדל: סוף). הכנסה לפני היעד הנוכחי לא משנה את היעד | operator |
| `route.move` | `entityId`, `index`, `lat`, `lon` | operator |
| `route.remove` | `entityId`, `index` | operator |
| `route.clear` | `entityId` | operator |
| `route.commit` | `entityId` | operator — editor only: copies the route edited during Play into the level; the level is saved when Play stops. `scenario` messages carry `routeDirty` per entity while playing in the editor. |
| `view.keyboard` | `releaseKeys`? | viewer — give the keyboard back to the Play viewport (and release held keys) so WASD from the streamed picture works |
| `view.edit` | `entityId`, `addPoints` | operator — selection and "add points" for clicks in Unreal's own (streamed) picture |
| `scenario.list` | — | viewer |
| `scenario.save` | `name` | operator |
| `scenario.load` | `name` | operator |
| `view.focus` | `entityId` או `lat`, `lon` | viewer (משפיע רק על תצוגה במסך המחולל, אם יש) |
| `view.streamMode` | `on` (bool) | viewer. המסך של המחולל מוצג ב-Web כווידאו (Pixel Streaming): מסתיר את הפאנל של Unreal ואת הודעות המנוע על המסך, ו-`false` מחזיר אותם |

כל פקודה עוברת דרך אותן פונקציות שהפאנל ב-Unreal משתמש בהן היום (`SetWaypointGeo`, `RemoveWaypoint`, `SetUsePathPlanning` וכו'), כך שאין שני מסלולי לוגיקה.

### 3.3א השער (צעד 3.3)

מימוש ב-`Gateway/` (Node.js 22, בלי חבילות npm). הדפדפן נכנס דרך `https://<server>:8443`, מתחבר (cookie חתום, HttpOnly) ופותח `wss://<server>:8443/api`. ההבדלים מול חיבור ישיר למחולל:

- אין צורך ב-`hello`: התפקיד נקבע מהמשתמש. `hello` עדיין מחזיר `gateway` ו-`welcome`.
- הודעה נוספת מהשער: `gateway` עם `generator` (`connected` / `disconnected`), `user`, `role`. נשלחת בחיבור ובכל שינוי בחיבור למחולל.
- `welcome` מהשער כולל `user`, ו-`participantId` = `gateway`.
- קודי שגיאה נוספים: `unavailable` (המחולל לא מחובר), `timeout` (אין תשובה תוך 10 ש'), `rate_limited` (יותר מ-30 פקודות בשנייה), `forbidden` (נבדק כבר בשער).
- השער מתחבר למחולל כ-`operator` עם `OperatorToken`, ומתחבר מחדש אוטומטית.
- כל כניסה ופקודה נרשמות ב-`data/audit.log` עם המשתמש והכתובת.

### 3.3ב מפה (צעד 3.4)

השער מגיש מפות: `GET /api/maps` מחזיר לכל מפה `id`, `name`, `width`, `height`, `tileSize`, `maxZoom`, `origin` (עיגון התרחיש) ו-`affine` (פיקסל ⇄ מטרים מזרח/צפון מהעיגון), ואם כוילה: `calibrated` ו-`calibration`. האריחים ב-`/maps/<id>/<z>/<x>_<y>.jpg`, רק למשתמש מחובר. כיול נשמר ב-`POST /api/maps/<id>/georef` (admin) ומבוטל ב-`DELETE`. המפה עצמה משתמשת רק בפקודות הקיימות (`route.add` עם `index`, `route.move`, `route.remove`).

### 3.4 תפקידים

| תפקיד | מי | רואה | יכול |
|---|---|---|---|
| `viewer` | צופה, מקליט | הכל | רק צפייה ו-`scenario.list` |
| `uut-operator` | מפעיל UUT | הכל | צפייה. בשלב 4: פקודות לישויות שהסימולטור שלו בעלים עליהן |
| `operator` | מפעיל המחולל | הכל | כל הפקודות על ישויות המחולל |
| `admin` | מנהל | הכל | כמו operator, וגם ניהול משתמשים בשער |

השער מנפיק את ה-`token` אחרי התחברות ומכניס את התפקיד לתוכו. המחולל מאמת את ה-token (מפתח משותף עם השער) ולא מכיר משתמשים.

---

## 4. Sync Bus (שלב 4)

הגדרת הבתים המדויקת: `Docs/SyncBus.md`. מימוש: `UScenarioSyncSubsystem` (Unreal) ו-`Tools/syncbus` (Node).

### 4.1 תעבורה

- UDP multicast ברשת המקומית: קבוצה `239.192.77.1`, פורט `7781` (ניתן להגדרה). TTL = 1, לא יוצא מהרשת.
- **פאזה א':** JSON (אותן רשומות כמו למעלה), נוח לדיבוג ו-Wireshark.
- **פאזה ב':** קידוד בינארי קומפקטי לאותן רשומות (החלטה בצעד 4.1: FlatBuffers או מבנה קבוע). שדה `v` מבדיל בין הקידודים.
- הודעה אחת ≤ 1,200 בתים (בלי פרגמנטציה).

### 4.2 סוגי הודעות

| type | שולח | קצב |
|---|---|---|
| `Join` / `Leave` | כל משתתף | בהצטרפות וביציאה |
| `Heartbeat` | כל משתתף | 1 הרץ: `participantId`, `role`, רשימת הישויות שבבעלותו |
| `EntityState` | בעל הישות בלבד | ראו 4.3 |
| `EntityRemove` | בעל הישות | בהסרה |
| `ClockSync` | `masterId` | 10 הרץ, ומיד בכל שינוי |
| `Event` | כל משתתף | כשקורה |
| `Command` | אורקסטרטור / מחולל | פקודה לבעל ישות (למשל `route.set`), עם `ack` |

### 4.3 בעלות ו-Dead Reckoning

- לכל ישות יש בעלים אחד (`ownerId`). רק הוא שולח `EntityState` שלה. כל השאר יוצרים **ישות רפאים** (ghost) עם מודל והתנגשות, ומזיזים אותה לפי Dead Reckoning בין עדכונים.
- מודל ברירת מחדל `FVW` (מהירות קבועה במסגרת העולם, כמו ב-DIS): ‎`p(t) = p₀ + v₀·(t − t₀)`‎ ב-ENU. בהמשך: `RVW` עם קצב סיבוב.
- הבעלים מריץ את אותו מודל על מה ששלח, ושולח עדכון כש:
  1. שגיאת המיקום > **0.3 מ'**, או שגיאת הכיוון > **2°**, או
  2. עברו **1 ש'** מהעדכון הקודם (heartbeat לישות נייחת), או
  3. התחיל או הפסיק לנוע.
  
  התקרה: 60 הרץ לישות. ישות שעוברת לרפאים מוחלקת (blend) לעדכון החדש לאורך 100–200 מ"ש במקום לקפוץ.
- ישות שלא קיבלה עדכון 5 ש' מסומנת כ-stale, ו-10 ש' מוסרת אצל המקבלים.
- **מימוש (צעד 4.2):** גודל הגוף מגיע בהודעת `EntityInfo` (סוג 7, כל 2 ש'). רכב רפאים ב-Unreal הוא `AScenarioGhostActor`: קופסת התנגשות בגודל הגוף במיקום של ה-DR, ורק התצוגה מוחלקת (0.15 ש'). רכב של המחולל שנעצר מולו מדווח `Blocked` עם `by: "UUT_01 @ uut-test"` (מזהה הישות @ מזהה המשתתף). פירוט: `Docs/SyncBus.md`.

### 4.4 התנגשויות בין רכבים

הפס **אינו** ה-Replication המובנה של Unreal (שרת אחד שמשכפל Actors ללקוחות). כל סימולטור הוא תוכנה נפרדת ובעלים של הישויות שלו, ולכן הדגם הוא בסגנון DIS: הבעלים מחשב, האחרים מציגים רפאים.

- **מניעת התנגשות:** לרפאים יש התנגשות חוסמת (BlockAll), וגודל לפי הדגם. זיהוי המכשולים של כל רכב (Sweep) רואה אותם כמו כל מכשול, ובולם לפני המרווח `StopMarginM`.
- **הרפאים מוצגים בזמן הנוכחי** (חיזוי קדימה ב-DR), לא באיחור של חוצץ אינטרפולציה כמו ב-Replication של Unreal (כ-100 מ"ש מאחור).
- **מצב קרבה:** כשישות זרה נמצאת במרחק פחות מ-**25 מ'** מישות שלי, אני שולח את המצב שלה בכל צעד (60 הרץ), בלי לחכות לסף ה-DR.
- **מגע:** אם בכל זאת יש מגע, כל צד שולח `Event` מסוג `Collision` (`entityId`, `otherId`, נקודה, מהירות יחסית). כל בעלים מחליט איך הישות שלו מגיבה. אין פתרון פיזיקלי משותף, והרפאים לא נדחפים.

**תקציב שגיאה** (רכב קרקעי עד 20 מ'/ש', מהירות סגירה עד 40 מ'/ש'):

| מקור | שגיאה במיקום הרפאים |
|---|---|
| סף DR (מחוץ למצב קרבה) | ≤ 0.3 מ' |
| בתוך מצב קרבה: צעד אחד (1/60 ש') × 20 מ'/ש' | ≤ 0.33 מ' בפנייה חדה, בפועל פחות (DR מכסה תנועה ישרה) |
| השהיית רשת מקומית (≤ 2 מ"ש) × 20 מ'/ש' | ≤ 0.04 מ' |
| הפרש שעונים (≤ 5 מ"ש) × 20 מ'/ש' | ≤ 0.1 מ' |
| **סה"כ במקרה גרוע** | **כ-0.5 מ'** |

המרווח `StopMarginM` = 1.0 מ' גדול מהשגיאה, ולכן רכב שבולם לפני רפאים עוצר בלי מגע. דרישה: `StopMarginM` ≥ 0.6 מ' לכל רכב שמשתתף בפס.

### 4.5 שעון

- `simTime` בכל הודעה הוא זמן השולח. כל משתתף מחשב `simTime` מקומי מ-`ClockSync` (`epochWallMs`, `timeScale`, `state`).
- Start, Pause ו-Stop עוברים דרך בעל השעון בלבד: משתתף אחר שולח `Command` לבעל השעון, ולא משנה את השעון שלו.
- דרישה: הפרש זמן בין משתתפים ≤ 5 מ"ש ברשת המקומית (מדידה בצעד 4.4; NTP/PTP במחשבי ה-HIL).

---

## 5. קצבים, בקצרה

| מה | קצב |
|---|---|
| צעד סימולציה במחולל | 60 הרץ קבוע |
| `state` ל-Web | 10 הרץ בריצה, 1 הרץ בעצירה |
| `EntityState` בפס | לפי סף DR, עד 60 הרץ לישות, לפחות 1 הרץ |
| `ClockSync` | 10 הרץ + בכל שינוי |
| `EntityState` במצב קרבה (< 25 מ' מישות זרה) | 60 הרץ |
| `Heartbeat` | 1 הרץ |

---

## 6. מיפוי לקוד הקיים

| רשומה / פקודה | ב-ScenarioCore היום |
|---|---|
| EntityState | `FScenarioEntityState` (חסרים: `ownerId`, `seq`, `pitchDeg`, `rollDeg`, `velEnu`, `dr`, `pathStatus`) |
| ClockState | `UScenarioClockSubsystem` (`GetRunState`, `GetSimTime`, `GetTimeScale`, `GetFixedStep`) |
| route.* | `InsertWaypointGeo`, `SetWaypointGeo`, `RemoveWaypoint`, `ClearRoute` |
| entity.setMotion | השדות `SpeedMps`, `bUsePathPlanning` (`SetUsePathPlanning`), `bAvoidObstacles`, `bLoopRoute` |
| scenario.* | `UScenarioFileLibrary::SaveScenario` / `LoadScenario` / `ListScenarios` / `BuildScenarioJson` |

---

## 7. שאלות פתוחות

1. **Datum של הגובה**: האם `alt` של העיגון (115.0 מ') הוא מעל פני הים או מעל האליפסואיד? חשוב לסנכרון עם סימולטורי UUT ו-Simulink.
2. ~~**Simulink**~~ — הוחלט: Simulink מתחבר ישירות לסימולטור Unreal שלו, והסימולטור הוא המשתתף בפס. הפס נשאר Unreal ⇄ Unreal (ועוד אורקסטרטור ומקליט), והקידוד הבינארי לא צריך להתאים ל-Simulink.
3. **אבטחה ברשת הסגורה**: האם צריך הצפנה בשער גם ברשת הפנימית, והאם הפס צריך אימות.
4. **בעלות על ישויות של UUT**: האם המחולל צריך להיות מסוגל לשלוח פקודות לישויות של UUT (למשל להציב אותן בנקודת התחלה), או שהן תמיד בשליטת הסימולטור שלהן.


### `view` (generator → clients, while the web shows Unreal's picture)

About 10 times a second when it changes: `cam` {lat, lon, alt}, `footprint` (4 ground corners: near left, near right, far right, far left; a corner above the horizon ends 2 km out), `viewW`, `viewH`, `hfovDeg`, and `labels` [{id, x, y, dist}] — where each entity's name goes, x/y from 0 to 1 of the viewport. In this mode Unreal does not draw its own name labels; the web draws them over the video.


### Mobility (plan 2.8)

`entity.setMotion` takes `mobility`: a profile from `Config/SimSpark/Mobility.json` (`road`, `offroad`, `foot`, ...; empty = by entity type). The profile picks the NavMesh agent of that kind of entity, the cost of each kind of ground (`road`, `terrain`) and the step / slope of the obstacle check. `scenario` carries `mobilityProfiles` [{name, label}]; each entity's `state.motion` carries `mobility` and `pathStatus`. Scenario files store `mobility` per entity.

Roads are marked on the NavMesh by one `ScenarioRoadAreas` actor in the level: *Mark roads* (Details panel) turns the road meshes into area boxes, then *Build Paths*.


### Behaviours (plan 6.1)

| Command | Body | Role |
|---|---|---|
| `entity.order` | `entityId`, `kind`, and what the kind needs: `lat`/`lon` (moveTo), `targetId` (escort), optional parameters (see `Config/SimSpark/Behaviors.json` defaults) | operator |
| `entity.cancelOrder` | `entityId` | operator |
| `entity.setRoutine` | `entityId`, `on` | operator |

Built-in kinds: `moveTo` (go to a point and stop), `hold` (stand still; `seconds` 0 = until cancelled), `escort` (keep `gapM` behind another entity, local or from another simulator; speed closes the gap over `catchUpSeconds`), `shuttle` (back and forth along the entity's own route, `dwellSeconds` at each end), `roam` (walk to random spots within `radiusM` of where it started, pausing; the default routine for people). A routine runs when the entity has no order; an order replaces another only at equal or higher precedence (operator > chained > routine).

`scenario` carries `behaviorKinds` [{kind, label, needs: none | point | entity}]. Each entity's state carries `behavior` {routine, routineOn, order, detail, orders (the kinds it may get, by mobility)}. Orders are not saved in scenario files (yet).


### Adding and removing entities

| Command | Body | Role |
|---|---|---|
| `entity.add` | `copyOf` (an entity to copy: its actor class, model and settings), `lat`, `lon`, `headingDeg`? (compass; default: the copied entity's heading), `id`? | operator — ack carries the new `entityId` (default: the copied name with the next free number) |
| `entity.remove` | `entityId` | operator |

Until the scenario is saved, `scenario` marks added entities with `unsaved: true` and lists removed ones in `removedUnsaved`. Scenario files now list every entity (`entitySet: "complete"`) with its actor `class` and, for added ones, `copyOf`; loading such a file adds the entities the level does not have and removes the ones the file does not list.

### Startup scenario

Play always starts from the level as it is saved in Unreal. Then the **startup scenario** is loaded (half a second in): the last scenario saved or loaded, kept in `Saved/Scenarios/_startup.json` {name, loadOnPlay}. This is how entities added during Play come back on the next Play. `scenario.setStartup` {loadOnPlay, name?} (operator) turns it on or off; `scenario` carries `startup` {name, loadOnPlay}.
