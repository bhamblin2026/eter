import sys
import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rows import ROWS, M, R, N
from openpyxl import Workbook
from openpyxl.styles import Font, PatternFill, Alignment, Border, Side
from openpyxl.utils import get_column_letter
from openpyxl.formatting.rule import CellIsRule, FormulaRule

rows=[]
for r in ROWS:
    part,sec,req,st,note,eff=r
    if st!=M and eff is None: eff="Közepes"
    rows.append((part,sec,req,st,note,eff if st!=M else "—"))

wb=Workbook()
F="Arial"
hdr_font=Font(name=F,bold=True,color="FFFFFF",size=10)
hdr_fill=PatternFill("solid",fgColor="2F3A4A")
thin=Side(style="thin",color="D0D4DA")
border=Border(left=thin,right=thin,top=thin,bottom=thin)
base=Font(name=F,size=10)
fills={M:PatternFill("solid",fgColor="D9F2E1"),R:PatternFill("solid",fgColor="FFF1CC"),N:PatternFill("solid",fgColor="F9D6D5")}

# --- Részletes
ws=wb.active; ws.title="Részletes"
heads=["#","Rész","Fejezet","Követelmény (a lista alapján)","Állapot","Mi van most az Éterben (0.149.0)","Becsült munka"]
ws.append(heads)
for i,(part,sec,req,st,note,eff) in enumerate(rows,1):
    ws.append([i,part,sec,req,st,note,eff])
widths=[5,30,26,58,11,70,14]
for c,w in enumerate(widths,1): ws.column_dimensions[get_column_letter(c)].width=w
for cell in ws[1]:
    cell.font=hdr_font; cell.fill=hdr_fill; cell.alignment=Alignment(vertical="center",wrap_text=True); cell.border=border
ws.row_dimensions[1].height=30
last=ws.max_row
for row in ws.iter_rows(min_row=2,max_row=last):
    for cell in row:
        cell.font=base; cell.border=border
        cell.alignment=Alignment(vertical="top",wrap_text=True)
    row[0].alignment=Alignment(vertical="top",horizontal="center")
    row[4].alignment=Alignment(vertical="top",horizontal="center")
    row[6].alignment=Alignment(vertical="top",horizontal="center")
for st,fill in fills.items():
    ws.conditional_formatting.add(f"E2:E{last}",CellIsRule(operator="equal",formula=[f'"{st}"'],fill=fill))
ws.freeze_panes="E2"
ws.auto_filter.ref=f"A1:G{last}"

# --- Összesítő
s=wb.create_sheet("Összesítő",0)
s["A1"]="NexGen-stílusú kívánságlista – összevetés az Éterrel"
s["A1"].font=Font(name=F,bold=True,size=14)
s["A2"]="Éter 0.149.0 (2026-12-25) alapján. A „Részletes” lap soronként mutatja a követelményt, az állapotot és a mostani megoldást."
s["A2"].font=Font(name=F,size=10,color="555555")
h=["Rész","Megvan","Részben","Nincs","Összesen","Megvan %","Megvan + részben %"]
s.append([]); s.append(h)
hr=4
for c,v in enumerate(h,1):
    cell=s.cell(row=hr,column=c); cell.font=hdr_font; cell.fill=hdr_fill; cell.border=border
    cell.alignment=Alignment(horizontal="center",vertical="center",wrap_text=True)
parts=[]
for r in rows:
    if r[0] not in parts: parts.append(r[0])
start=hr+1
for i,p in enumerate(parts):
    rr=start+i
    s.cell(row=rr,column=1,value=p)
    s.cell(row=rr,column=2,value=f'=COUNTIFS(Részletes!$B:$B,$A{rr},Részletes!$E:$E,"{M}")')
    s.cell(row=rr,column=3,value=f'=COUNTIFS(Részletes!$B:$B,$A{rr},Részletes!$E:$E,"{R}")')
    s.cell(row=rr,column=4,value=f'=COUNTIFS(Részletes!$B:$B,$A{rr},Részletes!$E:$E,"{N}")')
    s.cell(row=rr,column=5,value=f'=SUM(B{rr}:D{rr})')
    s.cell(row=rr,column=6,value=f'=IF(E{rr}=0,0,B{rr}/E{rr})')
    s.cell(row=rr,column=7,value=f'=IF(E{rr}=0,0,(B{rr}+C{rr})/E{rr})')
tr=start+len(parts)
s.cell(row=tr,column=1,value="Összesen")
for c in range(2,6):
    L=get_column_letter(c); s.cell(row=tr,column=c,value=f'=SUM({L}{start}:{L}{tr-1})')
s.cell(row=tr,column=6,value=f'=IF(E{tr}=0,0,B{tr}/E{tr})')
s.cell(row=tr,column=7,value=f'=IF(E{tr}=0,0,(B{tr}+C{tr})/E{tr})')
for rr in range(start,tr+1):
    for c in range(1,8):
        cell=s.cell(row=rr,column=c); cell.font=Font(name=F,size=10,bold=(rr==tr)); cell.border=border
        if c>1: cell.alignment=Alignment(horizontal="center")
    s.cell(row=rr,column=6).number_format="0%"; s.cell(row=rr,column=7).number_format="0%"
s.cell(row=start-1,column=2).fill=fills[M]; s.cell(row=start-1,column=3).fill=fills[R]; s.cell(row=start-1,column=4).fill=fills[N]
for c in (2,3,4): s.cell(row=start-1,column=c).font=Font(name=F,bold=True,size=10)
for c,w in enumerate([40,11,11,11,11,12,18],1): s.column_dimensions[get_column_letter(c)].width=w

# Munka szerinti bontás
wr=tr+3
s.cell(row=wr-1,column=1,value="Hiányzó és részleges tételek becsült munka szerint").font=Font(name=F,bold=True,size=11)
for c,v in enumerate(["Becsült munka","Részben","Nincs","Összesen"],1):
    cell=s.cell(row=wr,column=c,value=v); cell.font=hdr_font; cell.fill=hdr_fill; cell.border=border; cell.alignment=Alignment(horizontal="center")
for i,e in enumerate(["Kicsi","Közepes","Nagy","Nagyon nagy"]):
    rr=wr+1+i
    s.cell(row=rr,column=1,value=e)
    s.cell(row=rr,column=2,value=f'=COUNTIFS(Részletes!$G:$G,$A{rr},Részletes!$E:$E,"{R}")')
    s.cell(row=rr,column=3,value=f'=COUNTIFS(Részletes!$G:$G,$A{rr},Részletes!$E:$E,"{N}")')
    s.cell(row=rr,column=4,value=f'=B{rr}+C{rr}')
    for c in range(1,5):
        cell=s.cell(row=rr,column=c); cell.font=Font(name=F,size=10); cell.border=border
        if c>1: cell.alignment=Alignment(horizontal="center")

lr=wr+7
notes=["Jelmagyarázat:",
"Megvan – a program ma is tudja (esetleg más néven vagy más elrendezésben).",
"Részben – van rá megoldás, de nem teljes, vagy nem úgy működik, ahogy a lista kéri.",
"Nincs – nincs ilyen funkció.",
"Becsült munka: Kicsi = néhány óra–1 nap; Közepes = néhány nap; Nagy = 1–3 hét; Nagyon nagy = több hét, az adatmodell vagy az architektúra változásával. Saját becslés, nem ígéret.",
"A legnagyobb hiányzó egységek: védett, többórás műsor, zárolás és logimport (XIII.), teljes cart/cut kezelés és több cut egy carton (III–V.), több állomás egy gépről (I.), jogosultságok és audit (X.), vészhelyzeti playlistek (IX.), szimuláció és logverziók (VI–VII.)."]
for i,t in enumerate(notes):
    c=s.cell(row=lr+i,column=1,value=t); c.font=Font(name=F,size=10,bold=(i==0)); c.alignment=Alignment(wrap_text=False)
s.freeze_panes="A5"
wb.save(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'docs', 'Eter-NexGen-osszevetes.xlsx'))
print(len(rows))
