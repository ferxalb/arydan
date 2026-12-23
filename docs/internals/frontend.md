# Frontend

Read at most 65,537 bytes to detect oversize files. Reject invalid UTF-8 before parsing. The parser requests one token at a time. Byte offsets are zero-based and half-open in the original file including CRLF. EOF has an empty span at source length. A non-ASCII unsupported character spans its full UTF-8 encoding. Errors without a source location use [0,0).

A streaming parser resolves and lowers in source order. First detected error wins after the file size and UTF-8 preflight. Inspect counts all atoms in the file. Semantic errors may precede later syntax errors in multiply-invalid files.

| Stable codes | Meaning |
| --- | --- |
| E001 / E002 / E003 | byte, term or fuel budget |
| E010 / E011 / E012 | file access, encoding or invocation |
| E101 / E102 | unsupported character or unexpected token |
| E103 / E104 / E105 | expected identifier, expression or sum continuation/close |
| E201 / E202 / E203 | missing main, wrong result or out-of-range literal |
| E004 | allocation failure |
| E204–E207 | unknown local, unknown callee, arity, duplicate |
| E301 / E401 | invalid IR or expanded budget, arithmetic trap |
| E501 / E502 | build failure, unsupported native driver |

Codes identify categories. Messages may improve. Emit only the first error. Future multiple diagnostics sort by logical path, start, end, code and message.
