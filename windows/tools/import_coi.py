"""Build the bundled COI question bank from the four supplied quiz files."""

import argparse
import json
import re
from pathlib import Path
from xml.etree import ElementTree
from zipfile import ZipFile


WORD = "{http://schemas.openxmlformats.org/wordprocessingml/2006/main}"
QUESTION = re.compile(r"(\d+)\.\s+(.+)")
CHOICE = re.compile(r"([A-D])[.)]\s*(.+)")
ANSWER = re.compile(r"Answer:\s*([A-D])", re.IGNORECASE)
LETTERS = "ABCD"


def paragraph_text(paragraph):
    return "".join(
        (node.text or "") if node.tag == WORD + "t" else "\n"
        for node in paragraph.iter()
        if node.tag in (WORD + "t", WORD + "br", WORD + "cr")
    )


def word_body(path):
    with ZipFile(path) as document:
        root = ElementTree.fromstring(document.read("word/document.xml"))
    return root.find(WORD + "body")


def answer_table(body):
    key = {}
    tables = body.findall(WORD + "tbl")
    if len(tables) != 1:
        raise ValueError("The Legal System must have one answer-key table")
    rows = tables[0].findall(WORD + "tr")
    for row in rows[1:]:
        cells = [paragraph_text(cell).strip() for cell in row.findall(WORD + "tc")]
        for number, answer in zip(cells[::2], cells[1::2], strict=True):
            number = int(number)
            if number in key or answer not in tuple(LETTERS):
                raise ValueError(f"Invalid Legal System key at question {number}")
            key[number] = answer
    return key


def record(source, number, block, answer):
    if len(block) != 5 or not block[0] or answer not in tuple(LETTERS):
        raise ValueError(f"{source} question {number}: expected a stem, four choices and an answer")
    choices = []
    for letter, line in zip(LETTERS, block[1:], strict=True):
        match = CHOICE.fullmatch(line)
        if not match or match[1] != letter:
            raise ValueError(f"{source} question {number}: invalid choice {letter}: {line!r}")
        choices.append(match[2])
    return dict(source=source, number=number, question=block[0], options=choices, keyedOption=LETTERS.index(answer))


def inline_records(source, lines, numbered=True):
    block = []
    number = 0
    for line in lines:
        answer = ANSWER.fullmatch(line)
        if answer:
            number += 1
            if numbered:
                question = QUESTION.fullmatch(block[0]) if block else None
                if not question or int(question[1]) != number:
                    raise ValueError(f"{source}: expected question {number}")
                block[0] = question[2]
            yield record(source, number, block, answer[1].upper())
            block = []
        else:
            block.append(line)
    if block:
        raise ValueError(f"{source}: text after the last answer: {block!r}")


def clean_lines(text):
    return [line.strip() for line in text.splitlines() if line.strip()]


def build(source_dir):
    unit1 = source_dir / "questions-COI Unit 1 100 MCQ.txt"
    unit2 = word_body(source_dir / "COI _QUIZ _Unit 2.docx")
    legal = word_body(source_dir / "The Legal System(mcq).docx")
    unit4 = word_body(source_dir / "Unit 4  50 MCQs (1).docx")

    unit2_text = "\n".join(paragraph_text(paragraph) for paragraph in unit2.findall(WORD + "p"))
    unit2_title, *unit2_lines = clean_lines(unit2_text)
    if unit2_title != "Unit 2 (COI)  QUIZ":
        raise ValueError("Unexpected Unit 2 heading")
    unit2_records = list(inline_records("Unit 2", unit2_lines, numbered=False))
    # Retain the keyed option and clarify the formal removal order under Article 124(4).
    # https://www.sci.gov.in/constitution/
    for row in unit2_records:
        if row["question"] == "A Supreme Court judge can be removed by:":
            row["answerOverride"] = (
                "Parliament through the constitutionally prescribed process. "
                "The President issues the removal order after an address by each House (Article 124(4))."
            )

    key = answer_table(legal)
    legal_records = []
    for paragraph in legal.findall(WORD + "p"):
        lines = clean_lines(paragraph_text(paragraph))
        question = QUESTION.fullmatch(lines[0]) if lines else None
        if question:
            number = int(question[1])
            legal_records.append(record("The Legal System", number, [question[2], *lines[1:]], key.pop(number, None)))
    if key:
        raise ValueError(f"Unused Legal System answers: {sorted(key)}")

    unit4_lines = []
    for paragraph in unit4.findall(WORD + "p"):
        lines = clean_lines(paragraph_text(paragraph))
        if lines and QUESTION.fullmatch(lines[0]):
            unit4_lines.extend(lines)

    unit4_records = list(inline_records("Unit 4", unit4_lines))
    # Keep the supplied key and display the procedure in Article 368(2).
    # https://sansad.in/ls/legislation/introduction
    for row in unit4_records:
        if row["question"] == "A Constitutional Amendment Bill requires prior permission of the:":
            row["answerOverride"] = (
                "No prior permission is required under Article 368(2). "
                "The President gives assent after the bill is duly passed."
            )

    sections = (
        (100, list(inline_records("Unit 1", clean_lines(unit1.read_text(encoding="utf-8-sig"))))),
        (50, unit2_records),
        (50, legal_records),
        (50, unit4_records),
    )
    bank = []
    for count, records in sections:
        if [row["number"] for row in records] != list(range(1, count + 1)):
            raise ValueError(f"Expected {count} consecutive records, found {len(records)}")
        bank.extend(records)
    return bank


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source_directory", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    rows = [json.dumps(row, ensure_ascii=False) for row in build(args.source_directory)]
    script = "// Generated by windows/tools/import_coi.py.\n'use strict';\nconst coiBank = [\n  "
    args.output.write_text(script + ",\n  ".join(rows) + "\n];\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
