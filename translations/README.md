# Translations

The application is written in English. Every user-visible string goes through Qt's
translation system (`tr()` / `QCoreApplication::translate`). Each language has one `.ts` file
here, which is built into the program as a `.qm` file under `:/i18n`.

- `twisted-harness-designer_cs.ts`: Czech.
- `twisted-harness-designer_en.ts` holds only the English **plural forms**
  ("1 wire" / "2 wires"). It is always loaded, below the chosen language.

The program uses the system's language, or the one picked in *Edit > Preferences > General >
Language*, which lists every language there is a catalog for. A text without a translation is
shown in English. The MCP server always answers in English (docs/MCP.md).

## Improving or adding a language without building the program

1. Take the `.ts` file of the language from this folder. For a new language, take a copy of
   `twisted-harness-designer_cs.ts` (it holds every text), and in Qt Linguist set the target
   language in *Edit > Translation File Settings*; replace the Czech texts.
2. Translate it in Qt Linguist. Keep the `%1`, `%2` and `%n` placeholders, any `<b>` marks, and
   fill in every plural form. An `&` stands before the letter that opens a menu item or field
   with Alt; use a letter once in each menu.
3. *File > Release As* writes the `.qm` file.
4. In the program: *Edit > Preferences > General > Add Translation...*, pick the `.qm` file,
   choose the language, press OK and restart.

The file is copied to a `translations` folder beside your own parts library (in
`portable-data` in portable mode) and is used before a built-in translation of the same
language. Delete it there to go back to the built-in one. Add only files from people you trust.

## Adding a language to the program

1. In the top-level `CMakeLists.txt`, add its code to `I18N_TRANSLATED_LANGUAGES`:

   ```cmake
   qt_standard_project_setup(REQUIRES 6.8 I18N_SOURCE_LANGUAGE en I18N_TRANSLATED_LANGUAGES cs de)
   ```

2. Re-configure, then create or refresh the `.ts` files from the sources:

   ```sh
   cmake --preset debug
   cmake --build --preset debug --target update_translations
   ```

   This writes `translations/twisted-harness-designer_de.ts`.
3. Translate it as above, then build. Preferences offers it by itself.
   Qt's own texts (OK, Cancel, print dialog) for it are built in when Qt has them.
4. Add the language to `menusHaveNoRepeatedMnemonics_data` and `builtInLanguages` in
   `tests/app/tst_translations.cpp`. The test also checks the placeholders of every `.ts` file here.

Run `update_translations` again whenever source strings change; existing translations are
kept and changed strings are marked unfinished (shown in English until translated).

`lupdate` finds a string's context from the class written before `tr()`. An alias
(`using D = SomeDialog; D::tr(...)`) gives an empty context, and the text is never translated.
