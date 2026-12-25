# Translating Éter

The interface texts are in plain files, not in the C++ code. Each entry is *Hungarian source text → translation*.
Built-in languages live in `i18n/{en,de,nl,pt,fr}.json`. Any other language is a single file, `translations/<code>.json`,
which Éter loads at startup — **no rebuild needed**. A file named like a built-in language (`de.json`) overrides it.
Anything not translated is shown in English.

## Workflow (by hand, spreadsheet or AI)

1. Export a table with the Hungarian text, the English reference and an empty column for your language:

   ```
   python3 scripts/i18n_tool.py export es --missing -o es.csv
   ```

   Open `es.csv` in a spreadsheet (UTF-8), or give it to an AI tool with the instruction: *“Translate the last column from
   the English column, keep %1 %2 placeholders, \n line breaks and & shortcut markers exactly, use „ ” or “ ” instead of
   straight quotes.”*
2. Check and import the filled table:

   ```
   python3 scripts/i18n_tool.py import es es.csv --name "Español" --locale es_ES
   ```

   The tool refuses rows whose `%1…%9` placeholders or `\n` line breaks differ from the source, and warns about
   `&` shortcuts and HTML tags. It writes `translations/es.json`.
3. Copy that file to the translations folder (Settings → Language → *Translation files folder…*), restart Éter and pick
   the language in Settings. Send the file to the project (a pull request or an issue) to have it included.

Re-run `export … --missing` after a new release to get only the new texts; `import` merges into the existing file.
`python3 scripts/i18n_tool.py check es` shows how much is translated and validates the file.

## File format

```json
{
 "@language": "Español",
 "@locale": "es_ES",
 "Zene": "Música",
 "Törlöd: %1?": "¿Borrar %1?"
}
```

`@language` is the name shown in the language list, `@locale` sets number and date formats. Keys and values use
C-style escapes (`\n` for a line break), exactly as in `i18n/en.json`.

Language codes are 2–3 letters, optionally with a region (`es`, `pt_PT`). `hu` (the source language) cannot be replaced.
