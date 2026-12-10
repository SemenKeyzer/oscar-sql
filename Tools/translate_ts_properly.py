#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Draft translations for the untranslated strings of the .ts catalogues, through the
Anthropic API.

    python Tools/translate_ts_properly.py                 every catalogue
    python Tools/translate_ts_properly.py Deutsch.de ...  only the ones named

The catalogues and their languages are those of ts_draft.LANGUAGES, which is the one
list kept up to date; English.en_UK is deliberately not in it.  Which messages need a
translation, and whether a translation is usable, are decided by ts_draft too
(untranslated() and problems_with()), so this script and the hand-drafting route of
ts_draft.py apply the same rules.  A translation that fails a check - a lost %1, a
changed HTML tag, a different number of line breaks - is reported and left empty.

Translations stay type="unfinished": they are drafts for a translator to review in
Linguist.  Plural (numerus) messages are skipped, since the number of plural forms
depends on the language.

The file is parsed with ElementTree to decide what needs translating, but the
translations are spliced back into the raw file text rather than written out from
the tree.  ElementTree's writer cannot reproduce a Qt .ts file: it discards the
<!DOCTYPE TS> declaration and every XML comment, and re-indents the whole
document in its own style.  Splicing leaves every other byte exactly as lupdate
wrote it.

Catalogues are translated in parallel, one thread each; each thread writes only its
own file.  Token usage is totalled and printed at the end, with the cost it implies.

Copyright (c) 2026 The OSCAR Team
"""
import sys
import threading
from concurrent.futures import ThreadPoolExecutor

from anthropic import Anthropic

import ts_draft
import ts_splice

MODEL = "claude-opus-5-5"
# Thinking cannot be turned off on Claude Opus 5.5; effort is the only control.
# "medium" is the model's default, stated here so a later model change keeps it.
EFFORT = "medium"
PRICE_IN, PRICE_OUT = 4.00, 20.00      # USD per million tokens, Claude Opus 5.5
BATCH_SIZE = 20
WORKERS = 8

_usage_lock = threading.Lock()
_usage = {'input': 0, 'output': 0}
_print_lock = threading.Lock()


def log(lang, text):
    """Print one line prefixed with the catalogue name, without interleaving threads."""
    with _print_lock:
        print(f"[{lang}] {text}", flush=True)


def translate_messages_batch(messages_batch, client, target_language, lang):
    """Translate a batch of messages; returns {position in batch (1-based): text}."""
    prompt = f"""Translate the following English user-interface strings of OSCAR, a desktop
program that shows the data recorded by CPAP machines and oximeters, into {target_language}.

Each string is shown with the name of the part of the program it comes from, in square
brackets, and sometimes a note for the translator after "NOTE:". Use them to choose the
right meaning of short or ambiguous strings; do not translate or repeat them.

IMPORTANT RULES:
- Keep format variables (%1, %2, %3, %n, etc.) exactly as they are
- Keep HTML tags (<b>, </b>, <i>, </i>, etc.) exactly as they are
- A line break inside a string is shown as \\n; keep the same number of them
- Preserve any leading or trailing spaces in the source string exactly
- Device names, brand names and abbreviations (OSCAR, CPAP, BiPAP, ResMed, SpO2, etc.)
  stay in English
- Return ONLY the translations, one per line, numbered to match

Format:
1. [translation]
2. [translation]
... etc

Sources to translate:
"""
    for i, msg in enumerate(messages_batch, 1):
        display_source = msg['source'].replace('\n', '\\n')
        note = msg['comment'].replace('\n', ' ')
        prompt += f"\n{i}. [{msg['context']}] {display_source}"
        if note:
            prompt += f"    NOTE: {note}"
    prompt += "\n\nProvide translations:"

    try:
        response = client.messages.create(
            model=MODEL,
            max_tokens=16000,
            output_config={"effort": EFFORT},
            messages=[{"role": "user", "content": prompt}],
        )
    except Exception as e:
        log(lang, f"error translating batch: {e}")
        return {}

    with _usage_lock:
        _usage['input'] += response.usage.input_tokens
        _usage['output'] += response.usage.output_tokens

    if response.stop_reason == "refusal":
        # A safety classifier occasionally declines a harmless batch (seen once on a
        # batch of oximeter-import strings).  Splitting it and asking again for each
        # half has always gone through.
        if len(messages_batch) == 1:
            log(lang, f"refused: {messages_batch[0]['source'][:60]!r}")
            return {}
        half = len(messages_batch) // 2
        log(lang, f"batch of {len(messages_batch)} refused; retrying in halves")
        first = translate_messages_batch(messages_batch[:half], client, target_language, lang)
        second = translate_messages_batch(messages_batch[half:], client, target_language, lang)
        first.update({pos + half: text for pos, text in second.items()})
        return first

    # response.content holds thinking blocks as well as text; take the text ones.
    response_text = "".join(block.text for block in response.content
                            if block.type == "text")
    if not response_text:
        detail = getattr(response, 'stop_details', None)
        log(lang, f"no text in response (stop_reason={response.stop_reason}"
                  f"{', ' + str(detail) if detail else ''})")
        return {}
    if response.stop_reason == "max_tokens":
        log(lang, "response hit max_tokens; batch truncated")

    translations = {}
    for line in response_text.strip().split('\n'):
        line = line.rstrip('\r\n')  # Strip only newline chars; preserve spaces
        if not line or not line[0].isdigit():
            continue
        dot_idx = line.find('.')
        if dot_idx > 0:
            try:
                num = int(line[:dot_idx])
            except ValueError:
                continue
            rest = line[dot_idx + 1:]
            # Remove exactly the one separator space after "N. "; preserve the rest
            trans = rest[1:] if rest.startswith(' ') else rest
            if trans:
                translations[num] = trans
    return translations


def translate_catalogue(lang, client):
    """Translate every untranslated message of one catalogue and splice the results in.

    Returns (translated, rejected, wanted).
    """
    target_language = ts_draft.LANGUAGES[lang]
    ts_file = ts_draft.ts_path(lang)
    messages, total_messages = ts_draft.untranslated(lang)
    if not messages:
        log(lang, "nothing to translate")
        return 0, 0, 0

    # {document index -> (is_variant, translation)}, spliced in one pass at the end.
    resolved = {}
    rejected = 0
    for batch_start in range(0, len(messages), BATCH_SIZE):
        batch = messages[batch_start:batch_start + BATCH_SIZE]
        translations = translate_messages_batch(batch, client, target_language, lang)
        for position, msg in enumerate(batch, 1):
            if position not in translations:
                continue
            # The model returns "\n" as two characters, because that is how the
            # sources were shown to it in the prompt.
            text = translations[position].replace('\\n', '\n')
            problems = ts_draft.problems_with(msg['source'], text)
            if problems:
                rejected += 1
                log(lang, f"rejected ({', '.join(problems)}): {msg['source'][:60]!r}")
                continue
            resolved[msg['index']] = (msg['is_variant'], text)
        log(lang, f"{min(batch_start + BATCH_SIZE, len(messages))}/{len(messages)}")

    if resolved:
        text, newline = ts_splice.read_text(ts_file)
        text, spliced = ts_splice.splice_translations(
            text, resolved, total_messages, newline)
        ts_splice.write_text(ts_file, text)
    log(lang, f"done: {len(resolved)}/{len(messages)} translated, {rejected} rejected")
    return len(resolved), rejected, len(messages)


def main():
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    langs = sys.argv[1:] or list(ts_draft.LANGUAGES)
    unknown = [lang for lang in langs if lang not in ts_draft.LANGUAGES]
    if unknown:
        print("unknown catalogue: %s (known: %s)"
              % (', '.join(unknown), ', '.join(ts_draft.LANGUAGES)))
        return 2

    client = Anthropic()
    with ThreadPoolExecutor(max_workers=WORKERS) as pool:
        results = dict(zip(langs, pool.map(lambda l: translate_catalogue(l, client), langs)))

    print("=" * 60)
    missing = 0
    for lang, (done, rejected, wanted) in results.items():
        print(f"{lang:18} {done:5}/{wanted:<5} rejected {rejected}")
        missing += wanted - done
    cost = (_usage['input'] * PRICE_IN + _usage['output'] * PRICE_OUT) / 1e6
    print(f"tokens: {_usage['input']} in, {_usage['output']} out; about ${cost:.2f}")
    return 1 if missing else 0


if __name__ == '__main__':
    sys.exit(main())
