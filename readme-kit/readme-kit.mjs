#!/usr/bin/env node
// readme-kit — canonical README hero generator + GitHub-flavored Markdown gate + local preview.
// Usage: node readme-kit.mjs lint <repoRoot> | sync <repoRoot> | preview <repoRoot> <out.html>
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const SELF_DIR = path.dirname(fileURLToPath(import.meta.url));
const CONFIG_CANDIDATES = ["readme-kit/config.json", "readme-kit.config.json"];

const BLOCK_TAGS = "address|article|aside|base|basefont|blockquote|body|caption|center|col|colgroup|dd|details|dialog|dir|div|dl|dt|fieldset|figcaption|figure|footer|form|frame|frameset|h[1-6]|head|header|hr|html|iframe|legend|li|link|main|menu|menuitem|nav|noframes|ol|optgroup|option|p|param|search|section|summary|table|tbody|td|tfoot|th|thead|title|tr|track|ul";
const HTML_START = new RegExp("^ {0,3}<\\/?(?:" + BLOCK_TAGS + ")(?=[\\s>/]|$)", "i");
const ALERTS = ["NOTE", "TIP", "IMPORTANT", "WARNING", "CAUTION"];

function fail(msg) { console.error("readme-kit: " + msg); process.exit(2); }

function loadConfig(root) {
  for (const rel of CONFIG_CANDIDATES) {
    const p = path.join(root, rel);
    if (fs.existsSync(p)) return { path: p, cfg: JSON.parse(fs.readFileSync(p, "utf8")) };
  }
  fail("no readme-kit config in " + root);
}

function resolveVersion(root, cfg) {
  const v = cfg.version;
  const src = fs.readFileSync(path.join(root, v.file), "utf8");
  const m = src.match(new RegExp(v.regex));
  if (!m) fail("version not found in " + v.file);
  return m[1];
}

function shieldEsc(text) {
  const doubled = String(text).replace(/-/g, "--").replace(/_/g, "__");
  return encodeURIComponent(doubled).replace(/[()'*!]/g, (c) => "%" + c.charCodeAt(0).toString(16).toUpperCase());
}

function badgeUrl(b, version) {
  return "https://img.shields.io/badge/" + shieldEsc(b.label) + "-" + shieldEsc(String(b.message).replace("{version}", version)) + "-" + b.color;
}

function generateHero(cfg, version) {
  const L = [];
  L.push("<!-- readme-kit:begin hero -->");
  L.push('<div align="center">', "");
  L.push('<img src="' + cfg.banner.src + '" alt="' + cfg.banner.alt + '" width="' + cfg.banner.width + '">', "");
  L.push("<h1>" + cfg.name + "</h1>", "");
  L.push("**" + cfg.tagline + "**", "");
  L.push(cfg.badges.map((b) => "![" + b.alt + "](" + badgeUrl(b, version) + ")").join(" "), "");
  L.push(cfg.nav.map((n) => "[" + n.label + "](" + n.href + ")").join(" • "), "");
  L.push("</div>");
  L.push("<!-- readme-kit:end hero -->");
  return L.join("\n");
}

function splitHero(text) {
  const begin = text.indexOf("<!-- readme-kit:begin hero -->");
  if (begin >= 0) {
    const endMark = "<!-- readme-kit:end hero -->";
    const end = text.indexOf(endMark, begin);
    if (end < 0) fail("hero begin marker without end marker");
    return { before: text.slice(0, begin), hero: text.slice(begin, end + endMark.length), after: text.slice(end + endMark.length) };
  }
  const m = text.match(/^([\s\S]*?<\/div>[^\n]*\n?)/);
  if (!m) fail("could not locate existing hero block (no <div align=center>...</div>)");
  return { before: "", hero: m[1].replace(/\n+$/, ""), after: text.slice(m[1].length) };
}

function cmdSync(root) {
  const { cfg } = loadConfig(root);
  const version = resolveVersion(root, cfg);
  const readme = path.join(root, "README.md");
  const text = fs.readFileSync(readme, "utf8").replace(/\r\n/g, "\n");
  const { after } = splitHero(text);
  const hero = generateHero(cfg, version);
  const body = after.replace(/^\n+/, "");
  fs.writeFileSync(readme, hero + "\n\n" + body, "utf8");
  console.log("synced hero for " + cfg.name + " v" + version + " -> " + readme);
}

function pngSize(file) {
  const buf = fs.readFileSync(file);
  if (buf.length < 24 || buf.readUInt32BE(0) !== 0x89504e47) return null;
  return { width: buf.readUInt32BE(16), height: buf.readUInt32BE(20) };
}

function slug(text) {
  return String(text).replace(/<[^>]+>/g, "").trim().toLowerCase()
    .replace(/[^\p{L}\p{N}\s_-]/gu, "").replace(/\s+/g, "-");
}

function isExternal(target) {
  return /^(https?:|mailto:|tel:|data:|#)/i.test(target) || /^[a-z][a-z0-9+.-]*:/i.test(target);
}

function cmdLint(root) {
  const { cfg } = loadConfig(root);
  const version = resolveVersion(root, cfg);
  const readme = path.join(root, "README.md");
  const raw = fs.readFileSync(readme, "utf8");
  const errors = [];
  const push = (lineNo, msg) => errors.push("line " + lineNo + ": " + msg);

  if (raw.includes("\r")) errors.push("file: CRLF line endings (must be LF)");
  const text = raw.replace(/\r\n/g, "\n");
  if (!text.endsWith("\n")) errors.push("file: missing trailing newline");
  if (text.endsWith("\n\n")) errors.push("file: more than one trailing newline");

  const { before, hero, after } = splitHero(text);
  if (before.trim().length) errors.push("hero: unexpected content before hero block");
  const expected = generateHero(cfg, version);
  if (hero !== expected) {
    const got = hero.split("\n"), want = expected.split("\n");
    for (let i = 0; i < Math.max(got.length, want.length); i++) {
      if (got[i] !== want[i]) { errors.push("hero: mismatch at hero line " + (i + 1) + "\n    got:  " + JSON.stringify(got[i]) + "\n    want: " + JSON.stringify(want[i])); break; }
    }
    errors.push("hero: block differs from generated hero (run: node readme-kit/readme-kit.mjs sync .)");
  }
  if ((text.match(/<!-- readme-kit:begin hero -->/g) || []).length !== 1) errors.push("hero: begin marker must appear exactly once");

  const heroLineCount = hero.split("\n").length;
  const lines = after.replace(/^\n+/, "").split("\n");
  const offset = text.slice(0, text.indexOf(after.replace(/^\n+/, ""))).split("\n").length - 1;

  let inFence = false, fenceStart = 0;
  let inHtml = false, htmlStart = 0;
  let headings = [];
  let prevHeadingLevel = 2;
  let slugSeen = new Map();
  let table = null;
  let inList = false;

  // collect heading slugs first (need all before checking anchors)
  const collect = after.replace(/^\n+/, "").split("\n");
  let f = false;
  for (const l of collect) {
    if (/^\s*```/.test(l)) { f = !f; continue; }
    if (f) continue;
    const hm = l.match(/^(#{1,6})\s+(.+?)\s*#*$/);
    if (hm) headings.push({ level: hm[1].length, text: hm[2] });
    for (const h of l.matchAll(/<h([1-6])[^>]*>([\s\S]*?)<\/h\1>/gi)) headings.push({ level: Number(h[1]), text: h[2].replace(/<[^>]+>/g, "") });
  }
  const anchors = new Set();
  for (const h of headings) {
    const s = slug(h.text);
    const n = (slugSeen.get(s) || 0) + 1;
    slugSeen.set(s, n);
    anchors.add(n === 1 ? s : s + "-" + (n - 1));
  }

  const checkTarget = (lineNo, target, kind) => {
    if (!target) return;
    if (/^\{\{.*\}\}$/.test(target)) return;
    if (isExternal(target)) {
      if (target.startsWith("#")) {
        const a = decodeURIComponent(target.slice(1)).toLowerCase();
        if (!anchors.has(a)) push(lineNo, "broken anchor " + target + " (" + kind + ")");
      }
      return;
    }
    const clean = decodeURIComponent(target.split("#")[0].split("?")[0]);
    const abs = path.resolve(root, clean);
    if (!fs.existsSync(abs)) push(lineNo, "broken relative " + kind + " target " + target);
  };

  for (let i = 0; i < lines.length; i++) {
    const line = lines[i];
    const n = offset + i + 1;

    if (/^\s*```/.test(line)) {
      if (!inFence) { inFence = true; fenceStart = n; }
      else inFence = false;
      table = null;
      continue;
    }
    if (inFence) continue;

    if (line.includes("\t")) push(n, "tab character (use spaces)");
    if (line !== line.trimEnd()) push(n, "trailing whitespace");

    if (!line.trim()) { inHtml = false; table = null; continue; }

    // HTML block handling: starts at block tag, ends at blank line. Markdown inside is INERT.
    if (!inHtml && HTML_START.test(line)) { inHtml = true; htmlStart = n; }
    if (inHtml) {
      const rawBad = [];
      if (/!\[[^\]]*\]\(/.test(line)) rawBad.push("Markdown image");
      if (/(^|[^!])\[[^\]]+\]\([^)]+\)/.test(line)) rawBad.push("Markdown link");
      if (/\*\*/.test(line)) rawBad.push("Markdown bold");
      if (/^\s*#{1,6}\s/.test(line)) rawBad.push("Markdown heading");
      if (rawBad.length) push(n, rawBad.join(", ") + " inside an HTML block starting line " + htmlStart + " (renders literally on GitHub; put a blank line before Markdown or use HTML)");
    }

    if (/^>\s*\[[A-Z]+\]\s*$/.test(line.trim())) {
      const kind = line.trim().replace(/^>\s*\[!(.*)\]$/, "$1").replace(/^>\s*\[(.*)\]$/, "$1").trim();
      if (!ALERTS.includes(kind)) push(n, "unknown GitHub alert type " + kind);
    }

    // Headings
    const hm = line.match(/^(#{1,6})\s+(.+?)\s*#*$/);
    if (hm) {
      const lvl = hm[1].length;
      if (lvl === 1) push(n, "H1 is generated in the hero; body must start at H2");
      if (lvl > prevHeadingLevel + 1) push(n, "heading jump H" + prevHeadingLevel + " -> H" + lvl);
      prevHeadingLevel = lvl;
    }

    // Images outside hero
    if (/!\[[^\]]*\]\([^)]+\)/.test(line)) push(n, "bare Markdown image outside hero (must be <p align=\"center\"><img src=... width=natural alt=...></p>)");

    if (line.includes("<img ")) {
      const m = line.match(/^<p align="center"><img src="([^"]+)" width="(\d+)" alt="([^"]+)"><\/p>$/);
      if (!m) push(n, "body <img> must be a single centered tag: <p align=\"center\"><img src=\"...\" width=\"<natural>\" alt=\"...\"></p>");
      else {
        const abs = path.resolve(root, m[1]);
        if (!fs.existsSync(abs)) push(n, "missing image " + m[1]);
        else { const sz = pngSize(abs); if (!sz) push(n, "image is not a PNG: " + m[1]); else if (String(sz.width) !== m[2]) push(n, "img width " + m[2] + " != natural width " + sz.width + " for " + m[1]); }
        if (/^(https?:)?\/\/img\.shields\.io/.test(m[1])) push(n, "badge image outside hero");
      }
    }
    if (/^<p\b/.test(line) && !/^<p align="center">.*<\/p>$/.test(line)) push(n, "<p> outside hero must be one centered line <p align=\"center\">...</p>");

    // Markdown links and HTML href/src outside code
    for (const lm of line.matchAll(/(!?)\[([^\]]*)\]\(([^)\s]+)(?:\s+"[^"]*")?\)/g)) {
      if (lm[1] === "!") continue;
      checkTarget(n, lm[3], "link");
    }
    for (const am of line.matchAll(/(href|src)="([^"]+)"/g)) {
      if (am[1] === "src" && am[2].startsWith("http")) continue;
      checkTarget(n, am[2], am[1]);
    }

    // Tables
    if (/^\|/.test(line.trim())) {
      const cells = line.trim().replace(/^\|/, "").replace(/\|$/, "").split(/(?<!\\)\|/).length;
      if (!table) {
        table = { width: cells, start: n };
        if (!(lines[i + 1] && /^\|[\s:|-]+\|?\s*$/.test(lines[i + 1].trim()))) push(n, "table missing separator row");
      } else if (cells !== table.width) {
        push(n, "table column count " + cells + " != header " + table.width + " (table at line " + table.start + ")");
      }
    }
  }
  if (inFence) errors.push("unclosed code fence starting line " + (offset + fenceStart));
  // any http(s) badges inside hero already verified; ensure hero contains banner image with width
  if (!hero.includes('<img src="' + cfg.banner.src + '"')) errors.push("hero: banner missing");
  void heroLineCount;

  if (errors.length) {
    console.error("README GATE FAIL (" + cfg.name + "): " + errors.length + " problem(s)");
    for (const e of errors) console.error("  - " + e);
    process.exit(1);
  }
  console.log("README GATE PASS (" + cfg.name + " v" + version + "): hero canonical, links/images/tables/HTML blocks clean");
}

function esc(s) { return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;"); }

function inlineMd(text, root) {
  const tokens = [];
  const stash = (html) => "\u0000" + (tokens.push(html) - 1) + "\u0000";
  let s = text;
  s = s.replace(/!\[([^\]]*)\]\(([^)\s]+)\)/g, (m, alt, src) => stash(imgHtml(alt, src, root)));
  s = s.replace(/\[([^\]]+)\]\(([^)\s]+)\)/g, (m, label, href) => stash('<a href="' + esc(docUrl(href, root)) + '">' + esc(label) + "</a>"));
  s = s.replace(/`([^`]+)`/g, (m, c) => stash("<code>" + esc(c) + "</code>"));
  s = esc(s);
  s = s.replace(/\*\*([^*]+)\*\*/g, "<strong>$1</strong>");
  s = s.replace(/(^|[^*])\*([^*]+)\*(?!\*)/g, "$1<em>$2</em>");
  s = s.replace(/\u0000(\d+)\u0000/g, (m, i) => tokens[Number(i)] || "");
  return s;
}

function docUrl(href, root) {
  if (isExternal(href)) return href;
  const [p, frag] = href.split("#");
  const clean = decodeURIComponent(p || "");
  const abs = path.resolve(root, clean);
  return "file:///" + abs.replace(/\\/g, "/").split(" ").join("%20") + (frag ? "#" + frag : "");
}

function imgHtml(alt, src, root) {
  if (/^(https?:|data:)/i.test(src)) return '<img src="' + esc(src) + '" alt="' + esc(alt) + '" loading="lazy">';
  const abs = path.resolve(root, decodeURIComponent(src));
  return '<img src="' + esc("file:///" + abs.replace(/\\/g, "/")) + '" alt="' + esc(alt) + '" loading="lazy">';
}

function render(md, root) {
  const lines = md.replace(/\r\n/g, "\n").split("\n");
  const out = [];
  let i = 0;
  while (i < lines.length) {
    const line = lines[i];
    if (!line.trim()) { i++; continue; }
    if (/^ {0,3}<!--/.test(line)) { while (i < lines.length && !lines[i].includes("-->")) i++; i++; continue; }
    if (HTML_START.test(line)) {
      const buf = [];
      while (i < lines.length && lines[i].trim() !== "") { buf.push(lines[i]); i++; }
      const html = buf.join("\n").replace(/(href|src)="([^"]+)"/g, (m, a, v) => a + '="' + esc(docUrl(v, root)) + '"');
      out.push(html);
      continue;
    }
    if (/^```/.test(line.trim())) {
      const lang = line.trim().slice(3).trim();
      const buf = []; i++;
      while (i < lines.length && !/^```/.test(lines[i].trim())) { buf.push(lines[i]); i++; }
      i++;
      out.push("<pre><code" + (lang ? ' class="language-' + esc(lang) + '"' : "") + ">" + esc(buf.join("\n")) + "</code></pre>");
      continue;
    }
    const hm = line.match(/^(#{1,6})\s+(.+?)\s*$/);
    if (hm) { const lv = hm[1].length; out.push("<h" + lv + ' id="' + esc(slug(hm[2])) + '">' + inlineMd(hm[2], root) + "</h" + lv + ">"); i++; continue; }
    if (/^\s*\|/.test(line) && i + 1 < lines.length && /^\|[\s:|-]+\|?\s*$/.test(lines[i + 1].trim())) {
      const row = (l) => l.trim().replace(/^\|/, "").replace(/\|$/, "").split(/(?<!\\)\|/).map((c) => c.trim());
      const hdr = row(lines[i]); i += 2;
      const rows = [];
      while (i < lines.length && /^\s*\|/.test(lines[i])) { rows.push(row(lines[i])); i++; }
      let t = "<table><thead><tr>" + hdr.map((c) => "<th>" + inlineMd(c, root) + "</th>").join("") + "</tr></thead><tbody>";
      for (const r of rows) t += "<tr>" + r.map((c) => "<td>" + inlineMd(c, root) + "</td>").join("") + "</tr>";
      out.push(t + "</tbody></table>");
      continue;
    }
    if (/^\s*>/.test(line)) {
      const buf = [];
      while (i < lines.length && /^\s*>/.test(lines[i])) { buf.push(lines[i].trim().replace(/^>\s?/, "")); i++; }
      let alert = null;
      if (buf.length && /^\[!(NOTE|TIP|IMPORTANT|WARNING|CAUTION)\]$/.test(buf[0].trim())) { alert = buf.shift().trim().slice(2, -1).toLowerCase(); }
      const body = buf.filter((x) => x.trim() !== "").map((x) => "<p>" + inlineMd(x, root) + "</p>").join("");
      out.push(alert ? '<div class="markdown-alert markdown-alert-' + alert + '"><p class="markdown-alert-title">' + alert[0].toUpperCase() + alert.slice(1) + "</p>" + body + "</div>" : "<blockquote>" + body + "</blockquote>");
      continue;
    }
    if (/^\s*[-*+]\s+/.test(line)) {
      const items = [];
      while (i < lines.length && /^\s*[-*+]\s+/.test(lines[i])) { items.push(lines[i].replace(/^\s*[-*+]\s+/, "")); i++; }
      out.push("<ul>" + items.map((x) => "<li>" + inlineMd(x, root) + "</li>").join("") + "</ul>");
      continue;
    }
    if (/^\s*\d+\.\s+/.test(line)) {
      const items = [];
      while (i < lines.length && /^\s*\d+\.\s+/.test(lines[i])) { items.push(lines[i].replace(/^\s*\d+\.\s+/, "")); i++; }
      out.push("<ol>" + items.map((x) => "<li>" + inlineMd(x, root) + "</li>").join("") + "</ol>");
      continue;
    }
    const buf = [line.trim()]; i++;
    while (i < lines.length && lines[i].trim() && !HTML_START.test(lines[i]) && !/^(#{1,6}\s|\s*\||\s*>|\s*```|\s*[-*+]\s|\s*\d+\.\s|\s*<!--)/.test(lines[i])) { buf.push(lines[i].trim()); i++; }
    out.push("<p>" + buf.map((x) => inlineMd(x, root)).join("<br>") + "</p>");
  }
  return out.join("\n");
}

const CSS = "body{margin:0;background:#fff;color:#1f2328;font:16px/1.5 -apple-system,BlinkMacSystemFont,'Segoe UI',Helvetica,Arial,sans-serif}.gh{background:#f6f8fa;border-bottom:1px solid #d1d9e0;padding:12px 24px}.gh b{font-size:20px}.gh span{color:#59636e;border:1px solid #d1d9e0;border-radius:2em;padding:1px 8px;font-size:12px;margin-left:8px}.markdown-body{max-width:1012px;margin:24px auto;padding:0 32px 64px;line-height:1.5}.markdown-body h1,.markdown-body h2{border-bottom:1px solid #d1d9e0;padding-bottom:.3em;margin:24px 0 16px;font-weight:600}.markdown-body h1{font-size:2em}.markdown-body h2{font-size:1.5em}.markdown-body h3{font-size:1.25em;margin:24px 0 16px}.markdown-body a{color:#0969da;text-decoration:none}.markdown-body a:hover{text-decoration:underline}.markdown-body img{max-width:100%;height:auto}.markdown-body p[align=center]{text-align:center}.markdown-body code{background:#eff1f3;padding:.2em .4em;border-radius:6px;font-size:85%;font-family:ui-monospace,SFMono-Regular,Consolas,monospace}.markdown-body pre{background:#f6f8fa;padding:16px;overflow:auto;border-radius:6px}.markdown-body pre code{background:transparent;padding:0}.markdown-body table{border-collapse:collapse;display:block;width:max-content;max-width:100%;overflow:auto;font-size:14px;margin:0 0 16px}.markdown-body th,.markdown-body td{border:1px solid #d1d9e0;padding:6px 13px}.markdown-body th{background:#f6f8fa}.markdown-body tr:nth-child(2n){background:#f6f8fa66}.markdown-body blockquote{border-left:.25em solid #d1d9e0;color:#59636e;margin:0 0 16px;padding:0 1em}.markdown-body ul,.markdown-body ol{padding-left:2em;margin:0 0 16px}.markdown-alert{border-left:.25em solid #0969da;padding:0 1em;margin:0 0 16px}.markdown-alert-warning{border-left-color:#cf222e}.markdown-alert-important{border-left-color:#0969da}.markdown-alert-title{font-weight:600}";
const FOOT = '<div style="max-width:1012px;margin:0 auto 48px;padding:0 32px;color:#59636e;font-size:12px">readme-kit preview — mirrors GitHub GFM block rules (HTML blocks end at blank lines; Markdown inside them is inert).</div>';

function cmdPreview(root, outPath) {
  const { cfg } = loadConfig(root);
  const md = fs.readFileSync(path.join(root, "README.md"), "utf8");
  const body = render(md, root);
  const html = "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\"><title>" + esc(cfg.name) + " · README.md</title><style>" + CSS + "</style></head><body><div class=\"gh\"><b>" + esc(cfg.name) + "</b><span>Public</span></div><article class=\"markdown-body\">" + body + "</article>" + FOOT + "</body></html>";
  fs.writeFileSync(outPath, html, "utf8");
  console.log("preview written: " + outPath + " (" + html.length + " bytes)");
}

const [, , cmd, arg1, arg2] = process.argv;
if (cmd === "lint") cmdLint(path.resolve(arg1 || "."));
else if (cmd === "sync") cmdSync(path.resolve(arg1 || "."));
else if (cmd === "preview") cmdPreview(path.resolve(arg1 || "."), path.resolve(arg2 || "README-preview.html"));
else fail("usage: readme-kit.mjs lint|sync|preview <repoRoot> [out.html]");
