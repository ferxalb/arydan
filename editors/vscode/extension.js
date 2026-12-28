"use strict";

const cp = require("child_process");
const path = require("path");
const vscode = require("vscode");

const TIMEOUT_MS = 10000;
const MAX_OUTPUT = 1024 * 1024;

function cliCommand() {
  const cfg = vscode.workspace.getConfiguration("erydan");
  const cmd = cfg.get("command", "ery");
  return typeof cmd === "string" && cmd.trim().length > 0 ? cmd.trim() : "ery";
}

function runCli(args, cwd, stdinText) {
  return new Promise((resolve) => {
    const child = cp.execFile(
      cliCommand(),
      args,
      {
        cwd: cwd || undefined,
        timeout: TIMEOUT_MS,
        maxBuffer: MAX_OUTPUT,
        shell: false
      },
      (err, stdout, stderr) => {
        resolve({ err, stdout: stdout || "", stderr: stderr || "" });
      }
    );
    if (stdinText !== undefined && child.stdin) {
      child.stdin.end(stdinText);
    }
  });
}

function parseDiagnostic(document, stdout) {
  const trimmed = stdout.trim();
  if (!trimmed) {
    return [];
  }
  let obj;
  try {
    obj = JSON.parse(trimmed);
  } catch (_e) {
    return [];
  }
  if (!obj || obj.kind !== "diagnostic" || typeof obj.line !== "number") {
    return [];
  }
  const line = Math.max(0, obj.line - 1);
  const col = typeof obj.column === "number" ? Math.max(0, obj.column - 1) : 0;
  let endCol = col + 1;
  if (typeof obj.start === "number" && typeof obj.end === "number" && obj.end > obj.start) {
    endCol = col + (obj.end - obj.start);
  }
  const maxLine = Math.max(0, document.lineCount - 1);
  const clampedLine = Math.min(line, maxLine);
  const lineLen = document.lineAt(clampedLine).text.length;
  const start = new vscode.Position(clampedLine, Math.min(col, lineLen));
  const end = new vscode.Position(clampedLine, Math.min(Math.max(endCol, col + 1), Math.max(lineLen, col + 1)));
  const range = new vscode.Range(start, end);
  const code = typeof obj.code === "string" ? obj.code : "ERY";
  const message = typeof obj.message === "string" ? obj.message : "check failed";
  const diag = new vscode.Diagnostic(range, message, vscode.DiagnosticSeverity.Error);
  diag.code = code;
  diag.source = "erydan";
  return [diag];
}

async function checkDocument(document, collection) {
  if (document.languageId !== "erydan" || document.uri.scheme !== "file") {
    return;
  }
  if (!vscode.workspace.isTrusted) {
    collection.delete(document.uri);
    return;
  }
  const filePath = document.uri.fsPath;
  const cwd = path.dirname(filePath);
  const result = await runCli(["check", filePath, "--diagnostics", "json"], cwd);
  if (result.err && !result.stdout.trim()) {
    collection.delete(document.uri);
    return;
  }
  const diagnostics = parseDiagnostic(document, result.stdout);
  collection.set(document.uri, diagnostics);
}

function activate(context) {
  const collection = vscode.languages.createDiagnosticCollection("erydan");
  context.subscriptions.push(collection);

  context.subscriptions.push(
    vscode.workspace.onDidSaveTextDocument((doc) => {
      const checkOnSave = vscode.workspace.getConfiguration("erydan").get("checkOnSave", true);
      if (checkOnSave) {
        void checkDocument(doc, collection);
      }
    })
  );

  context.subscriptions.push(
    vscode.workspace.onDidCloseTextDocument((doc) => {
      collection.delete(doc.uri);
    })
  );

  context.subscriptions.push(
    vscode.languages.registerDocumentFormattingEditProvider("erydan", {
      async provideDocumentFormattingEdits(document) {
        if (!vscode.workspace.isTrusted || document.uri.scheme !== "file") {
          return [];
        }
        const filePath = document.uri.fsPath;
        const cwd = path.dirname(filePath);
        const result = await runCli(["fmt", "--check", filePath], cwd);
        if (!result.err) {
          return [];
        }
        if (result.stdout.includes("not formatted") || result.stderr.includes("not formatted") || result.err.code === 1) {
          const fs = require("fs");
          const before = await fs.promises.readFile(filePath, "utf8");
          if (before !== document.getText()) {
            return [];
          }
          const formatted = await runCli(["fmt", filePath], cwd);
          if (formatted.err) {
            return [];
          }
          const after = await fs.promises.readFile(filePath, "utf8");
          if (after === before) {
            return [];
          }
          const full = new vscode.Range(
            document.positionAt(0),
            document.positionAt(before.length)
          );
          return [vscode.TextEdit.replace(full, after)];
        }
        return [];
      }
    })
  );
}

function deactivate() {}

module.exports = { activate, deactivate };
