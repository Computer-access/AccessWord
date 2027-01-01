import sys, random, io
from docx import Document
from docx.shared import Pt, Inches, RGBColor
from docx.enum.text import WD_ALIGN_PARAGRAPH
from PIL import Image
random.seed(5)
K="ನ್ಯಾಯಶಾಸ್ತ್ರದಲ್ಲಿ ಪ್ರಮಾಣಗಳು ನಾಲ್ಕು ಎಂದು ಹೇಳಲಾಗಿದೆ ಪ್ರತ್ಯಕ್ಷ ಅನುಮಾನ ಉಪಮಾನ ಮತ್ತು ಶಬ್ದ ಇವುಗಳ ಸ್ವರೂಪವನ್ನು ವಿದ್ಯಾರ್ಥಿಗಳು ಕ್ರಮವಾಗಿ ತಿಳಿಯಬೇಕು ಪುಸ್ತಕದ ಮೊದಲ ಅಧ್ಯಾಯದಲ್ಲಿ ಲಕ್ಷಣ ಎರಡನೆಯದರಲ್ಲಿ ಉದಾಹರಣೆ ಮೂರನೆಯದರಲ್ಲಿ ಪರೀಕ್ಷೆ ಕಾಣುತ್ತದೆ ಶಿಕ್ಷಕರು ತರಗತಿಯಲ್ಲಿ ಚರ್ಚೆ ನಡೆಸುತ್ತಾರೆ".split()
S="प्रत्यक्षं ज्ञानं इन्द्रियार्थसन्निकर्षजन्यं भवति अनुमितिकरणम् अनुमानम् व्याप्तिविशिष्टपक्षधर्मताज्ञानं परामर्शः पर्वतो वह्निमान् धूमात् इति उदाहरणम्".split()
E="The students read the lesson in the morning and write a short summary of each chapter before the next class begins with questions about the examples and the definitions given by the teacher".split()
def words(src,n):
    o=[random.choice(src) for _ in range(n)]
    for i in range(7,n,9): o[i]+=","
    return " ".join(o)+"."
def make(path,pages):
    d=Document(); st=d.styles['Normal']; st.font.name='Nirmala UI'; st.font.size=Pt(12)
    for p in range(pages):
        d.add_heading(f"{p+1}. "+words(K,4)[:-1],1 if p%3==0 else 2)
        for i in range(4):
            q=d.add_paragraph(); q.alignment=WD_ALIGN_PARAGRAPH.JUSTIFY; q.paragraph_format.line_spacing=1.5
            src=[K,S,E,K][(i+p)%4]
            for k in range(6):
                r=q.add_run(words(src,9)+" "); r.bold=k==2; r.italic=k==4; r.font.name='Nirmala UI'
                if k==3: r.font.color.rgb=RGBColor(0x40,0,0x80)
        for i in range(3): d.add_paragraph(words(E if i%2 else K,8),style='List Bullet' if p%2 else 'List Number')
        if p%2==0:
            t=d.add_table(rows=6,cols=4); t.style='Table Grid'
            for r in t.rows:
                for c in r.cells: c.text=words(random.choice([K,E]),3)
        if p%3==1:
            im=Image.effect_noise((1200,800),60).convert("RGB"); b=io.BytesIO(); im.save(b,"PNG"); b.seek(0); d.add_picture(b,width=Inches(4))
    d.save(path)
make(sys.argv[1]+"/p10.docx",6); make(sys.argv[1]+"/p50.docx",34); make(sys.argv[1]+"/p200.docx",130)

def table(path):
    d=Document(); t=d.add_table(rows=220,cols=5); t.style='Table Grid'
    for r in t.rows:
        for c in r.cells: c.text=words(random.choice([K,E]),5)
    d.save(path)
def one(path):
    d=Document()
    for p in range(5):
        q=d.add_paragraph(words([K,S,E,K,E][p],900)); q.style.font.name='Nirmala UI'
    d.save(path)
def runs(path):
    d=Document()
    for p in range(70):
        q=d.add_paragraph()
        for i in range(45):
            r=q.add_run(random.choice([K,E,S][p%3])+" "); r.bold=i%3==0; r.italic=i%4==1; r.font.size=Pt(11+i%3); r.font.name=['Nirmala UI','Tunga','Arial Unicode MS'][i%3]; r.font.color.rgb=RGBColor(i*5,0,90)
    d.save(path)
def photos(path):
    d=Document()
    for p in range(10):
        for i in range(3): d.add_paragraph(words([K,E,S][i],45))
        im=Image.effect_noise((4000,3000),60).convert("RGB"); b=io.BytesIO(); im.save(b,"JPEG",quality=90); b.seek(0); d.add_picture(b,width=Inches(5))
    d.save(path)
table(sys.argv[1]+"/table10.docx"); one(sys.argv[1]+"/one10.docx"); runs(sys.argv[1]+"/runs10.docx"); photos(sys.argv[1]+"/photos10.docx")
