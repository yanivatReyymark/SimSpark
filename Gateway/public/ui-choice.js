"use strict";
// Which interface opens: the classic page (classic.html) or the new one (index.html).
// "/" opens the one used last; "/?ui=new" picks the new one. Loaded first, before the page renders.
(function () {
  try {
    const classic = /\/classic\.html$/.test(location.pathname);
    if (classic) localStorage.setItem("simspark.ui", "classic");
    else if (/[?&]ui=new\b/.test(location.search)) localStorage.setItem("simspark.ui", "new");
    else if (localStorage.getItem("simspark.ui") === "classic") location.replace("/classic.html");
  } catch (e) { /* storage off: always the new page */ }
})();
