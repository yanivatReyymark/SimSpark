"use strict";
document.getElementById("form").addEventListener("submit", async (ev) => {
  ev.preventDefault();
  const msg = document.getElementById("msg");
  msg.textContent = "";
  const res = await fetch("/api/login", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ name: document.getElementById("name").value, password: document.getElementById("password").value }),
  });
  if (res.ok) location.href = "/";
  else msg.textContent = (await res.json().catch(() => ({}))).error || "login failed";
});
