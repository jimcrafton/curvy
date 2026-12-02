"""Reads and edits docs/project-tracker.xlsx without Excel or openpyxl (system Python has neither).

The workbook is plain OOXML with inline strings: Summary (per-area COUNTIFS formulas and an "All areas" total), Tracker (one row per item,
columns ID, Area, Item, Status, Suggested priority, Notes, Verified) and Notes (row 11 holds the "Known limits" test-count snapshot).
Every write keeps the other parts byte for byte, checks that each XML part still parses, and replaces the file only then.
Close the workbook in Excel first: the script refuses while Excel's lock file (~$project-tracker.xlsx) exists.

    python tools/projectTracker.py check
    python tools/projectTracker.py areas
    python tools/projectTracker.py show SE-27
    python tools/projectTracker.py nextId SE
    python tools/projectTracker.py add --id SE-28 --area "Settings & UI" --item "..." --status Done --priority Medium --notes "..." --verified "..."
    python tools/projectTracker.py set AN-13 --status Done --appendNotes "..." --verified "..."
    python tools/projectTracker.py snapshot "standard button heights (SE-28): curvyTests 1403 pass 1 skipped release; GUI suite not run."
    python tools/projectTracker.py addArea "Code quality"

Text is given plain (write "&", not "&amp;"). `add` refuses an area that Summary does not count; add the area with `addArea` first
(or pass --newArea). `check` lists such areas, and is run after every write.
"""
import argparse
import datetime
import os
import re
import sys
import zipfile
from xml.dom import minidom
from xml.sax.saxutils import escape, unescape

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_PATH = os.path.join(ROOT, "docs", "project-tracker.xlsx")
SUMMARY = "xl/worksheets/sheet1.xml"
TRACKER = "xl/worksheets/sheet2.xml"
NOTES = "xl/worksheets/sheet3.xml"
COLUMNS = "ABCDEFG"
FIELDS = ["id", "area", "item", "status", "priority", "notes", "verified"]
STATUSES = ["Done", "In Progress", "Not Started", "Deferred"]
PRIORITIES = ["High", "Medium", "Low", ""]
TRACKER_STYLES = {"A": 18, "B": 18, "C": 19, "D": 18, "E": 18, "F": 19, "G": 19}

ROW_RE = re.compile(r'<row r="(\d+)"[^>]*?(?:/>|>(.*?)</row>)', re.S)
CELL_RE = re.compile(r'<c r="([A-Z]+)(\d+)"[^>]*?(?:/>|>(.*?)</c>)', re.S)


class TrackerError(Exception):
    pass


def cellText(body):
    if body is None:
        return ""
    formula = re.search(r"<f>(.*?)</f>", body, re.S)
    if formula is not None:
        return "=" + unescape(formula.group(1))
    return unescape("".join(re.findall(r"<t[^>]*>(.*?)</t>", body, re.S)))


def rowCells(rowBody):
    cells = {}
    for column, _, body in CELL_RE.findall(rowBody or ""):
        cells[column] = cellText(body)
    return cells


def stringCell(ref, style, text):
    if text == "":
        return f'<c r="{ref}" s="{style}" t="n" />'
    return f'<c r="{ref}" s="{style}" t="inlineStr"><is><t xml:space="preserve">{escape(text)}</t></is></c>'


class Workbook:
    def __init__(self, path):
        self.path = path
        with zipfile.ZipFile(path) as z:
            self.infos = z.infolist()
            self.parts = {i.filename: z.read(i.filename) for i in self.infos}

    def text(self, part):
        return self.parts[part].decode("utf-8")

    def setText(self, part, value):
        self.parts[part] = value.encode("utf-8")

    def trackerRows(self):
        rows = []
        for number, body in ROW_RE.findall(self.text(TRACKER)):
            if int(number) == 1:
                continue
            cells = rowCells(body)
            rows.append(dict(row=int(number), **{f: cells.get(c, "") for f, c in zip(FIELDS, COLUMNS)}))
        return rows

    def findRow(self, itemId):
        for row in self.trackerRows():
            if row["id"] == itemId:
                return row
        raise TrackerError(f"no tracker row with ID {itemId}")

    def summaryAreas(self):
        areas = {}
        for number, body in ROW_RE.findall(self.text(SUMMARY)):
            cells = rowCells(body)
            if cells.get("B", "").startswith("=COUNTIFS("):
                areas[cells.get("A", "")] = int(number)
        return areas

    def allAreasRow(self):
        for number, body in ROW_RE.findall(self.text(SUMMARY)):
            if rowCells(body).get("A") == "All areas":
                return int(number)
        raise TrackerError("Summary has no 'All areas' row")

    def save(self):
        lock = os.path.join(os.path.dirname(self.path), "~$" + os.path.basename(self.path))
        if os.path.exists(lock):
            raise TrackerError(f"{lock} exists: close the workbook in Excel first")
        for name, data in self.parts.items():
            if name.endswith(".xml") or name.endswith(".rels"):
                minidom.parseString(data)
        temp = self.path + ".new"
        with zipfile.ZipFile(temp, "w", zipfile.ZIP_DEFLATED) as out:
            for info in self.infos:
                out.writestr(info, self.parts[info.filename])
        with zipfile.ZipFile(temp) as check:
            for name in check.namelist():
                if name.endswith(".xml") or name.endswith(".rels"):
                    minidom.parseString(check.read(name))
        os.replace(temp, self.path)


def checkWorkbook(book):
    problems = []
    counted = book.summaryAreas()
    used = {}
    for row in book.trackerRows():
        used[row["area"]] = used.get(row["area"], 0) + 1
        if row["status"] not in STATUSES:
            problems.append(f"{row['id']} (row {row['row']}): status {row['status']!r} is not one of {STATUSES}")
    for area, count in used.items():
        if area not in counted:
            problems.append(f"area {area!r} ({count} rows) is not counted on Summary (python tools/projectTracker.py addArea \"{area}\")")
    allRow = book.allAreasRow()
    first = min(counted.values())
    last = max(counted.values())
    if last != allRow - 1:
        problems.append(f"Summary: the area rows end at {last} but 'All areas' is row {allRow}")
    summary = book.text(SUMMARY)
    for column in "BCDEF":
        if f"SUM({column}{first}:{column}{allRow - 1})" not in summary:
            problems.append(f"Summary: 'All areas' {column}{allRow} does not sum {column}{first}:{column}{allRow - 1}")
    ids = [r["id"] for r in book.trackerRows()]
    duplicates = sorted({i for i in ids if ids.count(i) > 1 and i != ""})
    if duplicates:
        problems.append(f"duplicate IDs: {duplicates}")
    return problems


def shiftSummaryRows(xml, fromRow):
    # Moves rows fromRow.. down one. Only relative row numbers move: "Tracker!$B$2" and "B$4" have a $ before the number and stay.
    def shiftRef(match):
        number = int(match.group(3))
        return f"{match.group(1)}{match.group(2)}{number + 1 if number >= fromRow else number}"

    def shiftFormula(match):
        return "<f>" + re.sub(r"(?<![A-Za-z])(\$?)([A-G])(\d+)", shiftRef, match.group(1)) + "</f>"

    def shiftRow(match):
        number = int(match.group(1))
        if number < fromRow:
            return match.group(0)
        text = re.sub(r'<row r="\d+"', f'<row r="{number + 1}"', match.group(0), count=1)
        text = re.sub(r'(<c r=")([A-Z]+)(\d+)', shiftRef, text)
        return re.sub(r"<f>(.*?)</f>", shiftFormula, text)

    return ROW_RE.sub(shiftRow, xml)


def addArea(book, area):
    if area in book.summaryAreas():
        raise TrackerError(f"Summary already counts {area!r}")
    allRow = book.allAreasRow()
    xml = shiftSummaryRows(book.text(SUMMARY), allRow)
    r = allRow
    cells = stringCell(f"A{r}", 8, area)
    for column in "BCDE":
        cells += f'<c r="{column}{r}" s="8"><f>COUNTIFS(Tracker!$B$2:$B$500,$A{r},Tracker!$D$2:$D$500,{column}$4)</f><v /></c>'
    cells += f'<c r="F{r}" s="8"><f>SUM(B{r}:E{r})</f><v /></c><c r="G{r}" s="9"><f>IF(F{r}=0,0,B{r}/F{r})</f><v /></c>'
    xml = xml.replace(f'<row r="{allRow + 1}"', f'<row r="{r}">{cells}</row><row r="{allRow + 1}"', 1)
    xml = re.sub(r"SUM\(([B-F])(\d+):(?:\1)" + str(allRow - 1) + r"\)",lambda m: f"SUM({m.group(1)}{m.group(2)}:{m.group(1)}{allRow})", xml)
    xml = re.sub(r'(<conditionalFormatting sqref=")([B-E])5:\2\d+(")', lambda m: f"{m.group(1)}{m.group(2)}5:{m.group(2)}{allRow}{m.group(3)}", xml)
    lastRow = max(int(n) for n, _ in ROW_RE.findall(xml))
    xml = re.sub(r'<dimension ref="A1:([A-Z]+)\d+" />', lambda m: f'<dimension ref="A1:{m.group(1)}{lastRow}" />', xml, count=1)
    book.setText(SUMMARY, xml)


def addRow(book, values):
    if any(r["id"] == values["id"] for r in book.trackerRows()):
        raise TrackerError(f"ID {values['id']} already exists")
    xml = book.text(TRACKER)
    last = max(int(n) for n, _ in ROW_RE.findall(xml))
    r = last + 1
    cells = "".join(stringCell(f"{c}{r}", TRACKER_STYLES[c], values.get(f, "")) for f, c in zip(FIELDS, COLUMNS))
    xml = xml.replace("</sheetData>", f'<row r="{r}">{cells}</row></sheetData>', 1)
    xml = re.sub(r'<dimension ref="A1:G\d+" />', f'<dimension ref="A1:G{r}" />', xml, count=1)
    book.setText(TRACKER, xml)
    return r


def setFields(book, itemId, values):
    target = book.findRow(itemId)
    for field, value in values.items():
        target[field] = value
    xml = book.text(TRACKER)
    r = target["row"]
    cells = "".join(stringCell(f"{c}{r}", TRACKER_STYLES[c], target[f]) for f, c in zip(FIELDS, COLUMNS))

    def replaceRow(match):
        return f'<row r="{r}">{cells}</row>' if int(match.group(1)) == r else match.group(0)

    book.setText(TRACKER, ROW_RE.sub(replaceRow, xml))
    return r


def addSnapshot(book, text, date):
    xml = book.text(NOTES)
    match = re.search(r'(<c r="A11"[^>]*><is><t[^>]*>)(.*?)(</t>)', xml, re.S)
    if match is None:
        raise TrackerError("Notes!A11 (Known limits snapshot) not found")
    old = match.group(2).replace("(latest)", "(earlier)", 1)
    new = escape(f"{date} (latest): {text.strip()} ") + old
    book.setText(NOTES, xml[:match.start(2)] + new + xml[match.end(2):])


def checkChoice(name, value, choices):
    if value is not None and value not in choices:
        raise TrackerError(f"{name} must be one of {choices}, not {value!r}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--file", default=DEFAULT_PATH)
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("check")
    sub.add_parser("areas")
    show = sub.add_parser("show")
    show.add_argument("id")
    nextId = sub.add_parser("nextId")
    nextId.add_argument("prefix")
    area = sub.add_parser("addArea")
    area.add_argument("area")
    snapshot = sub.add_parser("snapshot")
    snapshot.add_argument("text")
    snapshot.add_argument("--date", default=datetime.date.today().isoformat())
    for name in ("add", "set"):
        p = sub.add_parser(name)
        if name == "set":
            p.add_argument("id")
            p.add_argument("--appendNotes")
            p.add_argument("--area")
        else:
            p.add_argument("--id", required=True)
            p.add_argument("--area", required=True)
            p.add_argument("--newArea", action="store_true")
        p.add_argument("--item", required=(name == "add"))
        p.add_argument("--status", required=(name == "add"))
        p.add_argument("--priority")
        p.add_argument("--notes")
        p.add_argument("--verified")
    args = parser.parse_args()

    book = Workbook(args.file)
    try:
        if args.command == "check":
            problems = checkWorkbook(book)
            for problem in problems:
                print("PROBLEM:", problem)
            print("ok" if not problems else f"{len(problems)} problem(s)")
            return 1 if problems else 0
        if args.command == "areas":
            counted = book.summaryAreas()
            used = {}
            for row in book.trackerRows():
                used.setdefault(row["area"], []).append(row["id"])
            for name, ids in used.items():
                print(f"{name!r}: {len(ids)} rows, last {ids[-1]}, " + (f"Summary row {counted[name]}" if name in counted else "NOT COUNTED on Summary"))
            return 0
        if args.command == "show":
            for field, value in book.findRow(args.id).items():
                print(f"{field}: {value}")
            return 0
        if args.command == "nextId":
            numbers = [int(m.group(1)) for r in book.trackerRows() for m in [re.fullmatch(re.escape(args.prefix) + r"-(\d+)", r["id"])] if m]
            print(f"{args.prefix}-{(max(numbers) + 1 if numbers else 1):02d}")
            return 0
        if args.command == "addArea":
            addArea(book, args.area)
        elif args.command == "snapshot":
            addSnapshot(book, args.text, args.date)
        elif args.command == "add":
            checkChoice("status", args.status, STATUSES)
            checkChoice("priority", args.priority, PRIORITIES)
            if args.area not in book.summaryAreas():
                if not args.newArea:
                    raise TrackerError(f"Summary does not count area {args.area!r}: pick a counted area (see 'areas') or pass --newArea")
                addArea(book, args.area)
            values = {f: getattr(args, f) or "" for f in FIELDS}
            print("added row", addRow(book, values))
        elif args.command == "set":
            checkChoice("status", args.status, STATUSES)
            checkChoice("priority", args.priority, PRIORITIES)
            values = {f: getattr(args, f) for f in FIELDS[1:] if getattr(args, f, None) is not None}
            if args.appendNotes:
                values["notes"] = (values.get("notes", book.findRow(args.id)["notes"]).rstrip() + " " + args.appendNotes).strip()
            if not values:
                raise TrackerError("nothing to set")
            print("updated row", setFields(book, args.id, values))
        problems = checkWorkbook(book)
        book.save()
        for problem in problems:
            print("PROBLEM:", problem)
        print("saved", args.file)
        return 0
    except TrackerError as error:
        print("error:", error, file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
