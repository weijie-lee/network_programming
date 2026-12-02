const READ_KEY = "netstack-read";
const main = document.querySelector("#main");
const meter = document.querySelector("#meter");
const tabs = document.querySelector("#tabs");
let course = null;

function loadRead() {
  try {
    const parsed = JSON.parse(localStorage.getItem(READ_KEY) || "[]");
    return Array.isArray(parsed) ? parsed.filter((item) => typeof item === "string") : [];
  } catch {
    return [];
  }
}

function toggleRead(id) {
  const current = loadRead();
  const next = current.includes(id) ? current.filter((item) => item !== id) : [...current, id];
  localStorage.setItem(READ_KEY, JSON.stringify(next));
  renderMeter();
  render();
}

function allLessons() {
  return course.stages.flatMap((stage) => stage.lessons.map((lesson) => ({ stage, lesson })));
}

function renderMeter() {
  const total = allLessons().length;
  const done = loadRead().length;
  meter.textContent = `已读 ${done} / ${total}`;
}

function route() {
  const raw = decodeURIComponent(location.hash.replace(/^#/, "") || "/");
  const parts = raw.split("/").filter(Boolean);
  if (!parts.length) return { name: "home" };
  if (parts[0] === "read" && parts[1] && parts[2]) return { name: "lesson", stage: parts[1], slug: parts[2] };
  const stage = course.stages.find((item) => item.id === parts[0]);
  if (stage) return { name: "stage", stage: stage.id };
  return { name: "home" };
}

function el(tag, attrs = {}, children = []) {
  const node = document.createElement(tag);
  for (const [key, value] of Object.entries(attrs)) {
    if (key === "class") node.className = value;
    else if (key.startsWith("on") && typeof value === "function") node.addEventListener(key.slice(2), value);
    else if (value != null) node.setAttribute(key, value);
  }
  for (const child of children) node.append(child);
  return node;
}

function renderTabs(active) {
  tabs.replaceChildren();
  tabs.append(el("a", {
    class: "tab",
    href: "#/",
    "aria-current": active === "home" ? "page" : null,
  }, ["总览"]));
  for (const stage of course.stages) {
    tabs.append(el("a", {
      class: "tab",
      href: `#/${stage.id}`,
      "aria-current": active === stage.id ? "page" : null,
    }, [stage.title]));
  }
}

function inline(text) {
  const frag = document.createDocumentFragment();
  const re = /`([^`]+)`|\*\*([^*]+)\*\*/g;
  let last = 0;
  let match;
  while ((match = re.exec(text))) {
    frag.append(text.slice(last, match.index));
    if (match[1] != null) frag.append(el("code", {}, [match[1]]));
    else frag.append(el("strong", {}, [match[2]]));
    last = match.index + match[0].length;
  }
  frag.append(text.slice(last));
  return frag;
}

function renderMarkdown(md) {
  const root = document.createDocumentFragment();
  const lines = md.replace(/\r\n/g, "\n").split("\n");
  let i = 0;
  const skipTitle = lines[0]?.startsWith("# ");
  if (skipTitle) i = 1;

  function flushPara(buf) {
    if (!buf.length) return;
    root.append(el("p", {}, [inline(buf.join(" "))]));
  }

  let para = [];
  while (i < lines.length) {
    const line = lines[i];
    if (line.startsWith("```")) {
      flushPara(para);
      para = [];
      const buf = [];
      i += 1;
      while (i < lines.length && !lines[i].startsWith("```")) {
        buf.push(lines[i]);
        i += 1;
      }
      root.append(el("pre", {}, [el("code", {}, [buf.join("\n")])]));
      i += 1;
      continue;
    }
    if (line.startsWith("|")) {
      flushPara(para);
      para = [];
      const rows = [];
      while (i < lines.length && lines[i].startsWith("|")) {
        if (!/^\|\s*-+/.test(lines[i])) {
          rows.push(lines[i].split("|").slice(1, -1).map((cell) => cell.trim()));
        }
        i += 1;
      }
      const table = el("table");
      rows.forEach((row, index) => {
        const tr = el("tr");
        for (const cell of row) tr.append(el(index === 0 ? "th" : "td", {}, [inline(cell)]));
        table.append(tr);
      });
      root.append(table);
      continue;
    }
    if (/^#{2,3} /.test(line)) {
      flushPara(para);
      para = [];
      const level = line.startsWith("### ") ? "h3" : "h2";
      root.append(el(level, {}, [inline(line.replace(/^#{2,3} /, ""))]));
      i += 1;
      continue;
    }
    if (line.startsWith("> ")) {
      flushPara(para);
      para = [];
      root.append(el("blockquote", {}, [el("p", {}, [inline(line.slice(2))])]));
      i += 1;
      continue;
    }
    if (line.startsWith("- ")) {
      flushPara(para);
      para = [];
      const list = el("ul");
      while (i < lines.length && lines[i].startsWith("- ")) {
        list.append(el("li", {}, [inline(lines[i].slice(2))]));
        i += 1;
      }
      root.append(list);
      continue;
    }
    if (!line.trim()) {
      flushPara(para);
      para = [];
      i += 1;
      continue;
    }
    para.push(line.trim());
    i += 1;
  }
  flushPara(para);
  return root;
}

function home() {
  renderTabs("home");
  const grid = el("div", { class: "grid" });
  for (const stage of course.stages) {
    const read = stage.lessons.filter((lesson) => loadRead().includes(`${stage.id}/${lesson.slug}`)).length;
    grid.append(el("a", { class: "map-card", href: `#/${stage.id}` }, [
      el("h2", {}, [stage.title]),
      el("p", { class: "muted" }, [stage.blurb]),
      el("p", { class: "muted" }, [`${read} / ${stage.lessons.length} 篇已标记已读`]),
    ]));
  }
  main.replaceChildren(
    el("p", { class: "lead" }, [course.intro]),
    grid,
  );
}

function stagePage(stageId) {
  const stage = course.stages.find((item) => item.id === stageId);
  renderTabs(stageId);
  const list = el("div", { class: "grid" });
  stage.lessons.forEach((lesson, index) => {
    const id = `${stage.id}/${lesson.slug}`;
    list.append(el("a", { class: "card", href: `#/read/${stage.id}/${lesson.slug}` }, [
      el("p", { class: "muted" }, [`${index + 1 < 10 ? "0" : ""}${index + 1}`]),
      el("h2", {}, [lesson.title]),
      el("p", { class: "muted" }, [loadRead().includes(id) ? "已标记已读" : "未读"]),
    ]));
  });
  main.replaceChildren(
    el("h2", {}, [stage.title]),
    el("p", { class: "muted" }, [stage.blurb]),
    list,
  );
}

function lessonPage(stageId, slug) {
  const stage = course.stages.find((item) => item.id === stageId);
  const index = stage.lessons.findIndex((item) => item.slug === slug);
  const lesson = stage.lessons[index];
  const id = `${stage.id}/${lesson.slug}`;
  renderTabs(stageId);
  const nav = el("nav", { class: "lessons", "aria-label": "本阶段课文" });
  for (const item of stage.lessons) {
    nav.append(el("a", {
      class: "lesson-link",
      href: `#/read/${stage.id}/${item.slug}`,
      "aria-current": item.slug === slug ? "page" : null,
    }, [item.title, el("small", {}, [loadRead().includes(`${stage.id}/${item.slug}`) ? "已读" : "未读"])]));
  }
  const article = el("article");
  article.append(el("p", { class: "muted" }, [stage.title]));
  article.append(el("h2", {}, [lesson.title]));
  article.append(renderMarkdown(lesson.body));
  const prev = stage.lessons[index - 1];
  const next = stage.lessons[index + 1];
  const row = el("p", { class: "read-toggle" });
  if (prev) row.append(el("a", { href: `#/read/${stage.id}/${prev.slug}` }, ["上一篇"]), " · ");
  row.append(el("button", { class: "btn", onclick: () => toggleRead(id) }, [
    loadRead().includes(id) ? "取消已读" : "标记已读",
  ]));
  if (next) row.append(" · ", el("a", { href: `#/read/${stage.id}/${next.slug}` }, ["下一篇"]));
  article.append(row);
  main.replaceChildren(el("div", { class: "layout" }, [nav, article]));
}

function render() {
  const current = route();
  if (current.name === "stage") stagePage(current.stage);
  else if (current.name === "lesson") lessonPage(current.stage, current.slug);
  else home();
}

async function boot() {
  const response = await fetch("data/course.json", { cache: "no-cache" });
  if (!response.ok) throw new Error(`HTTP ${response.status}`);
  course = await response.json();
  renderMeter();
  render();
  window.addEventListener("hashchange", render);
}

boot().catch((error) => {
  main.textContent = `课程数据没有加载：${error.message}`;
});
