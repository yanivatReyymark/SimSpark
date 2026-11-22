# SimSpark ברשת סגורה (צעד 3.5)

מדריך להעברת המערכת לרשת פנימית בלי אינטרנט. השער והמפה לא תלויים באינטרנט:
- אין בהם חבילות npm.
- אין בהם כתובות חיצוניות. ה-CSP מתיר רק את השרת עצמו, ובדקתי שאין קישורים או גופנים מבחוץ.
- אריחי המפה נשמרים בתיקייה.

## 1. המחשבים והפורטים

```
 דפדפנים (כל מחשב ברשת) ──HTTPS 8443──▶ שרת: שער SimSpark ──WS 7780──▶ מחשב המחולל (Unreal)
                                                                        ▲
 סימולטורי UUT (שלב 4) ◀────────── UDP multicast 239.192.77.1:7781 ──────┘
```

| מחשב | פורט נכנס | ממי | הערה |
|---|---|---|---|
| שרת השער | TCP 8443 | כל הרשת | `install-service.ps1` פותח אותו בחומת האש (Domain / Private) |
| מחשב המחולל | TCP 7780 | השרת בלבד | ראו סעיף 4 |
| מחולל וסימולטורים (שלב 4) | UDP 7781, multicast | הרשת המקומית בלבד | TTL 1, לא עובר נתבים |

השער והמחולל יכולים לרוץ על אותו מחשב. במקרה כזה `generator.url` נשאר `ws://127.0.0.1:7780/scenario`, ולא צריך לפתוח את פורט 7780.

## 2. מה להעביר

על מחשב עם אינטרנט:
1. הורד את מתקין Node.js 22 LTS ל-Windows x64 (קובץ `.msi`) מ-nodejs.org.
2. בתיקייה `Gateway` הרץ:
   ```
   powershell -ExecutionPolicy Bypass -File make-offline-package.ps1 -NodeInstaller <נתיב ל-msi>
   ```
   ייווצר `SimSpark-Gateway-offline` לצד התיקייה של הפרויקט, ובו:
   - השער, בלי משתמשים, תעודות ולוגים מקומיים.
   - מתקין Node.js.
   - המדריך הזה.
3. העבר את התיקייה ברשת הסגורה במדיה המאושרת.

לכיול המפה שנשמר במחשב הפיתוח אין צורך: הוא כבר כלול בקובץ `public/maps/givatnili/map.json`.

## 3. התקנה על השרת

כל הפקודות מתוך התיקייה `Gateway`, בחלון `cmd` או PowerShell.

1. **Node.js:** התקן את ה-msi עם ברירות המחדל. בדוק עם `node --version` (צריך v22 ומעלה).
2. **הגדרות:** העתק את `config.example.json` ל-`config.json` ועדכן:
   - `generator.url`: כתובת מחשב המחולל, למשל `ws://10.0.0.20:7780/scenario`.
   - `generator.token`: סוד משותף עם המחולל (סעיף 4).
   - `tls.passphrase`: רק אם שינית את הסיסמה בשלב 3.
3. **תעודה:** הרץ
   ```
   powershell -ExecutionPolicy Bypass -File make-cert.ps1 -HostName <שם-השרת> -IpAddress <IP-של-השרת>
   ```
   הפקודה יוצרת שני קבצים:
   - `certs\server.pfx`: התעודה שהשער משתמש בה.
   - `certs\server.cer`: התעודה שמתקינים בלקוחות (סעיף 5).
4. **משתמש ראשון:** `node server.js adduser <שם> admin`. את שאר המשתמשים אפשר ליצור במסך Users בדף.
5. **בדיקה ידנית:** הרץ `node server.js` ופתח `https://<שם-השרת>:8443`. אחרי שהכל עובד, עצור עם Ctrl+C.
6. **הפעלה ברקע:** פתח PowerShell כ-Administrator והרץ:
   ```
   powershell -ExecutionPolicy Bypass -File install-service.ps1
   ```
   הסקריפט:
   - רושם משימה ב-Task Scheduler בשם "SimSpark Gateway" שעולה עם הפעלת המחשב, גם בלי התחברות משתמש.
   - מפעיל את השער מחדש תוך 5 שניות אם הוא נעצר.
   - פותח את הפורט בחומת האש.
   
   הלוג נכתב לקובץ `data\gateway.log`. הסרה: `uninstall-service.ps1`.
7. **ניטור:** הכתובת `https://<שם-השרת>:8443/api/health` מחזירה `ok` וגם מציינת אם המחולל מחובר. אין צורך בכניסה.

## 4. מחשב המחולל (Unreal)

1. **סוד משותף עם השער:** ב-`Config/DefaultGame.ini` של הפרויקט הוסף:
   ```ini
   [/Script/ScenarioCore.ScenarioApi]
   OperatorToken=<אותו סוד כמו generator.token>
   ```
   בלי טוקן, כל מי שמגיע לפורט 7780 יכול לשלוט במחולל.
2. **חומת אש:** אפשר כניסה לפורט 7780 רק מהשרת. PowerShell כ-Administrator:
   ```
   New-NetFirewallRule -DisplayName "SimSpark Scenario API" -Direction Inbound -Protocol TCP -LocalPort 7780 -RemoteAddress <IP-של-השרת> -Action Allow
   ```
3. **הרצה:** כרגע המחולל רץ מתוך ה-Editor, ב-Play. בבנייה ארוזה, ה-API נפתח באותו אופן. בבנייה ארוזה גם אפשר לשנות את הפורט והטוקן בשורת הפקודה: `-ScenarioApiPort=` ו-`-ScenarioApiToken=`.

## 5. מחשבי הלקוח (דפדפנים)

- **דפדפן:** Chrome או Edge עדכניים. לא צריך להתקין שום דבר נוסף.
- **אזהרת התעודה:** כדי שהדפדפן לא יזהיר, צריך להתקין את `server.cer` ב-"Trusted Root Certification Authorities" של המחשב. יש שתי דרכים:
  - **ידנית:** לחיצה כפולה על הקובץ, אחר כך Install Certificate, Local Machine, ו-Place all certificates in → Trusted Root Certification Authorities.
  - **בכל המחשבים בדומיין:** דרך Group Policy, בנתיב Computer Configuration → Windows Settings → Security Settings → Public Key Policies → Trusted Root Certification Authorities.
- **כתובת:** `https://<שם-השרת>:8443`. אם אין DNS ברשת, משתמשים ב-IP של השרת, ובתנאי שה-IP נכלל בתעודה (`-IpAddress` בשלב 3.3).

## 6. שעון

כבר עכשיו מומלץ, ובשלב 4 זה חובה: הסימולטורים צריכים שעון משותף, עם הפרש של 5 מ"ש לכל היותר. ברשת סגורה, הגדר את השרת כמקור זמן לכל המחשבים:
- **בשרת** (cmd כ-Administrator):
  ```
  reg add HKLM\SYSTEM\CurrentControlSet\Services\W32Time\TimeProviders\NtpServer /v Enabled /t REG_DWORD /d 1 /f
  w32tm /config /reliable:yes /update
  net stop w32time && net start w32time
  ```
- **בשאר המחשבים:**
  ```
  w32tm /config /manualpeerlist:<IP-של-השרת> /syncfromflags:manual /update
  ```
  אחר כך הרץ `w32tm /resync`.
- **בדיקה:**
  ```
  w32tm /stripchart /computer:<IP-של-השרת> /samples:5
  ```

## 7. עדכון גרסה

1. צור חבילה חדשה (סעיף 2) והעבר אותה.
2. על השרת הרץ `uninstall-service.ps1`.
3. העתק את הקבצים החדשים מעל התיקייה `Gateway`. אל תמחק את `data\`, את `certs\` ואת `config.json`, כי החבילה לא מכילה אותם.
4. הרץ שוב `install-service.ps1`.

## 8. גיבוי

כדאי לגבות באופן קבוע:
- `Gateway\data\`: משתמשים, מפתח החתימה, יומן הביקורת, הכיול והלוג.
- `Gateway\certs\`.
- `Gateway\config.json`.
- `Saved\Scenarios\` של המחולל.

## 9. בדיקת קבלה ברשת הסגורה

- [ ] אחרי הפעלה מחדש של השרת, `https://<שרת>:8443/api/health` מחזיר `ok`, בלי שאף משתמש מחובר.
- [ ] כניסה מדפדפן במחשב אחר, בלי אזהרת תעודה.
- [ ] `generator: connected`, והמפה מוצגת עם הישויות.
- [ ] Play, Stop ועריכת מסלול מהדפדפן עובדים.
- [ ] משתמש viewer לא יכול לשלוט.
- [ ] כיבוי המחולל מציג `disconnected`, והחיבור חוזר לבד כשהמחולל עולה.
- [ ] חיבור ישיר לפורט 7780 מכל מחשב שאינו השרת נחסם.
- [ ] `data\audit.log` מתעד את הכניסות והפקודות.
