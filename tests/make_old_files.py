# Makes tests/old/sample.doc, .xls and .ppt: written with python-docx, openpyxl and python-pptx and
# turned into the old formats by LibreOffice. Run it with an empty folder as the argument.
import datetime, os, subprocess, sys
import docx, openpyxl
from docx.shared import Pt
from openpyxl.styles import Font
from openpyxl.comments import Comment
from pptx import Presentation
from pptx.util import Inches

out = sys.argv[1]
d = docx.Document()
d.add_heading("ಮೊದಲ ಅಧ್ಯಾಯ", 1)
p = d.add_paragraph("This is ")
p.add_run("bold").bold = True
p.add_run(" and ")
p.add_run("italic").italic = True
p.add_run(" text. ಕನ್ನಡ ಪಠ್ಯ.")
d.add_heading("List and table", 2)
d.add_paragraph("First point", style="List Bullet")
d.add_paragraph("Second point", style="List Bullet")
t = d.add_table(rows=3, cols=3, style="Table Grid")
for r, row in enumerate([["Name", "Place", "Marks"], ["ರಾಮ", "Ankola", "45"], ["Sita", "Sirsi", "50"]]):
    for c, v in enumerate(row):
        t.cell(r, c).text = v
d.add_paragraph("After the table.")
d.add_page_break()
d.add_heading("Second chapter", 1)
d.add_paragraph("The end.")
d.save(os.path.join(out, "sample.docx"))

b = openpyxl.Workbook()
s = b.active
s.title = "Marks"
for row in [["Name", "Maths", "English", "Total"], ["ರಾಮ", 45, 50.5, "=SUM(B2:C2)"], ["Sita", 60, 70, "=SUM(B3:C3)"], ["Best", None, None, '=INDEX(A2:A3,MATCH(MAX(D2:D3),D2:D3,0))']]:
    s.append(row)
for c in s[1]:
    c.font = Font(bold=True)
s["A6"] = datetime.date(2026, 12, 26)
s["A6"].number_format = "dd-mm-yyyy"
s["A7"] = "Together"
s.merge_cells("A7:C7")
s["B2"].comment = Comment("Checked", "Teacher")
s["B2"].number_format = "0.00"
o = b.create_sheet("Second")
o["A1"] = "=Marks!D3*2"
b.save(os.path.join(out, "sample.xlsx"))

q = Presentation()
a = q.slides.add_slide(q.slide_layouts[0])
a.shapes.title.text = "ನಮ್ಮ ಶಾಲೆ"
a.placeholders[1].text = "Annual report"
a = q.slides.add_slide(q.slide_layouts[1])
a.shapes.title.text = "Results"
f = a.placeholders[1].text_frame
f.text = "All passed"
g = f.add_paragraph()
g.text = "Ten with first class"
g.level = 1
a.notes_slide.notes_text_frame.text = "Speak slowly."
a = q.slides.add_slide(q.slide_layouts[5])
a.shapes.title.text = "Table"
t = a.shapes.add_table(2, 2, Inches(1), Inches(2), Inches(6), Inches(2)).table
for r, row in enumerate([["Class", "Students"], ["Five", "30"]]):
    for c, v in enumerate(row):
        t.cell(r, c).text = v
q.save(os.path.join(out, "sample.pptx"))
for name, kind in (("sample.docx", "doc"), ("sample.xlsx", "xls"), ("sample.pptx", "ppt")):
    subprocess.run(["soffice", "--headless", "--convert-to", kind, "--outdir", out, os.path.join(out, name)], check=True)
