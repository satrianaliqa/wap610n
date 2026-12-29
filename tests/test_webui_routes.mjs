#!/usr/bin/env node
// Contract check: every /goform/*, /api/*.json, and /cgi-bin/*.cgi path
// referenced in webui/js/*.js must have a matching handler or file in the tree.

import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..");
const jsDir = path.join(root, "webui", "js");
const webSrcDir = path.join(root, "apps", "WebServer");
const cgiDir = path.join(root, "rootfs-star", "root", "mtlk", "web", "cgi-bin");

const readTreeText = (dir, exts) => {
  const out = [];
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    const full = path.join(dir, entry.name);
    if (entry.isDirectory()) {
      out.push(readTreeText(full, exts));
    } else if (exts.some((e) => entry.name.endsWith(e))) {
      out.push(fs.readFileSync(full, "utf8"));
    }
  }
  return out.join("\n");
};

const jsContent = readTreeText(jsDir, [".js"]);
const cContent = readTreeText(webSrcDir, [".c", ".h"]);

const collectMatches = (regex) => {
  const s = new Set();
  let m;
  while ((m = regex.exec(jsContent)) !== null) s.add(m[1]);
  return [...s].sort();
};

const goforms = collectMatches(/\/goform\/([A-Za-z0-9_]+)/g);
const apis = collectMatches(/\/api\/([A-Za-z0-9_]+\.json)/g);
const cgis = collectMatches(/\/cgi-bin\/([A-Za-z0-9_]+\.cgi)/g);

const errors = [];
let checks = 0;

// Upload forms are registered inside prebuilt binary blob mt_api.o / dispatched in webs.c
const blobRoutes = new Set(["upldForm", "upldImage", "sendFileForm"]);

for (const name of goforms) {
  checks++;
  const re = new RegExp(`websFormDefine\\s*\\(\\s*T\\("${name}"\\)`);
  if (!re.test(cContent) && !blobRoutes.has(name)) {
    errors.push(`Missing GoAhead websFormDefine for /goform/${name}`);
  }
}

for (const name of apis) {
  checks++;
  if (!cContent.includes(`/${name}`) && !cContent.includes(`"${name}"`)) {
    errors.push(`Missing API JSON handler for /api/${name}`);
  }
}

for (const name of cgis) {
  checks++;
  if (!fs.existsSync(path.join(cgiDir, name))) {
    errors.push(`Missing CGI script for /cgi-bin/${name}`);
  }
}

// Sanity: ensure removed dump_firmware.cgi is never referenced
if (cgis.includes("dump_firmware.cgi")) {
  errors.push("Removed /cgi-bin/dump_firmware.cgi is still referenced in webui/js");
}

if (errors.length > 0) {
  for (const e of errors) console.error(`  FAIL: ${e}`);
  console.error(`test_webui_routes.mjs: ${checks - errors.length} passed, ${errors.length} FAILED`);
  process.exit(1);
}

console.log(
  `test_webui_routes.mjs: ${checks} routes verified (${goforms.length} goform, ${apis.length} api, ${cgis.length} cgi), 0 failed`
);
