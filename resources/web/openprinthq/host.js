// The app's side of a page: calls to the hub go through the app, which holds the key. Whatever the hub says is shown as
// text and never as markup.
(function () {
  const waiting = new Map(), handlers = {};
  let last = 0;
  const post = (message) => window.wx && window.wx.postMessage(JSON.stringify(message));
  const ask = (message, progress) => new Promise((done) => {
    const id = ++last;
    waiting.set(id, { done, progress });
    post({ ...message, id });
  });
  window.HandleStudio = (message) => {
    if (typeof message === "string") message = JSON.parse(message);
    const own = waiting.get(message.id);
    if (message.command === "answer") {
      waiting.delete(message.id);
      if (own) own.done({ ...message, ok: message.status >= 200 && message.status < 300 });
    } else if (message.command === "progress") {
      if (own && own.progress) own.progress(message.percent);
    } else if (handlers[message.command]) handlers[message.command](message);
  };
  window.host = {
    post, ask,
    on: (command, handler) => { handlers[command] = handler; },
    get: (path) => ask({ command: "api", method: "GET", path }),
    send: (path, body) => ask({ command: "api", method: "POST", path, body }),
    picture: async (path) => (await ask({ command: "picture", path })).picture || "",
    close: () => post({ command: "close_page" }),
  };
  // el("div.card", {onclick}, "text", child...)
  window.el = (what, attributes, ...children) => {
    const [tag, ...classes] = what.split(".");
    const node = document.createElement(tag || "div");
    if (classes.length) node.className = classes.join(" ");
    if (attributes instanceof Node || typeof attributes !== "object" || attributes === null) { children.unshift(attributes); attributes = {}; }
    for (const [key, value] of Object.entries(attributes)) {
      if (value === undefined || value === null || value === false) continue;
      if (key.startsWith("on")) node.addEventListener(key.slice(2), value);
      else if (key === "style") node.style.cssText = value;
      else if (key in node && key !== "list") node[key] = value;
      else node.setAttribute(key, value);
    }
    node.append(...children.flat().filter((child) => child !== null && child !== undefined && child !== false));
    return node;
  };
  // The square a project or a file shows itself in: its picture when `find` brings one, and words when there is none.
  window.pictured = (find) => {
    const box = el("div.thumb.none");
    Promise.resolve(find).then((got) => {
      if (typeof got === "string") got = { url: got };
      if (got.url) box.replaceWith(el("img.thumb", { alt: "", src: got.url }));
      else box.textContent = got.words || "No picture";
    });
    return box;
  };
  // A project's picture is that of the newest version's project file, or of the first file there that has one. `get`
  // answers a path with {status, body} and `picture` answers one with a data URL.
  const covers = new Map();
  window.cover = (project, get, picture) => {
    const key = `${project.id} ${project.updated_at}`;
    if (!covers.has(key)) covers.set(key, (async () => {
      if (project.picture_file) return picture(`/library/files/${project.picture_file}/picture`);
      const answer = await get(`/desktop/projects/${project.id}`);
      if (!(answer.status >= 200 && answer.status < 300 && answer.body)) { covers.delete(key); return ""; }
      const files = (answer.body.versions || []).flatMap((v) => [...(v.files || [])].sort((a, b) => (b.kind === "project") - (a.kind === "project")));
      if (!files.length) return { words: "No files yet" };
      for (const file of files.slice(0, 3)) { const url = await picture(`/library/files/${file.id}/picture`); if (url) return url; }
      return "";
    })());
    return covers.get(key);
  };
  window.$ = (selector) => document.querySelector(selector);
  window.show = (selector, on) => { document.querySelectorAll(selector).forEach((node) => { node.hidden = !on; }); };
  window.color = (value) => /^#[0-9a-f]{6}/i.test(value || "") ? value.slice(0, 7) : "#8a97a3";
  window.duration = (seconds) => {
    if (!seconds) return "";
    const minutes = Math.max(1, Math.round(seconds / 60)), h = Math.floor(minutes / 60);
    return h ? `${h} h ${minutes % 60} min` : `${minutes} min`;
  };
  window.ago = (at) => {
    const when = new Date(at);
    if (!at || isNaN(when)) return "";
    const days = Math.floor((new Date().setHours(0, 0, 0, 0) - new Date(when).setHours(0, 0, 0, 0)) / 864e5);
    const time = when.toLocaleTimeString([], { hour: "numeric", minute: "2-digit" });
    return days <= 0 ? `Today, ${time}` : days === 1 ? `Yesterday, ${time}` : when.toLocaleDateString([], { month: "short", day: "numeric", year: when.getFullYear() === new Date().getFullYear() ? undefined : "numeric" });
  };
  addEventListener("contextmenu", (event) => { if (!event.target.closest("input, textarea")) event.preventDefault(); });
  addEventListener("dragover", (event) => event.preventDefault());
  addEventListener("drop", (event) => event.preventDefault());
  addEventListener("keydown", (event) => { if (event.key === "Escape" && !window.noEscape) host.close(); });
  addEventListener("load", () => post({ command: "ready" }));
})();
