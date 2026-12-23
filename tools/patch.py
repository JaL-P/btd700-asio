import sys
p=sys.argv[1]; s=open(p,encoding='utf-8').read()
def rep(a,b,n=1):
    global s
    assert s.count(a)==n,(a,s.count(a)); s=s.replace(a,b)
for ph in ['Design','Build','Review','Fix']:
    rep(f"phase: '{ph}' }})", f"phase: '{ph}', model: MODEL }})")
rep("phase: 'Research' })", "phase: 'Research', model: MODEL })")
rep("const PROJ = ROOT + '/btd700-asio'", "const PROJ = ROOT + '/btd700-asio'\nconst MODEL = 'claude-opus-5-6'")
rep("(PDF, MOSTLY IMAGES - use the Read tool on the PDF with pages ranges to view it visually, do not rely on pdftotext alone)", "(20 pages, already rendered to PNG at ${ROOT}/manual-pages/page-01.png .. page-20.png; diagrams and icons are only visible there. Read cannot render the PDF itself)")
rep('read the BTD 700 manual VISUALLY (Read tool, pages "1-20", then "21-40" etc. until done).', 'read the BTD 700 manual VISUALLY: open all 20 PNGs with the Read tool, several per turn in parallel, and use pdftotext -layout on the PDF to cross-check wording and the specs table.')
rep("Put downloaded third-party", """An earlier run was interrupted after about a minute. It left ${ROOT}/probe (probe.cpp, build.bat, out.txt; unreviewed) and ${ROOT}/thirdparty/asiosdk/ASIOSDK (SDK already extracted). Check and reuse these instead of starting over.
Keep commands quick: run independent slow commands in parallel in one turn, and make measurement scripts finish in about a minute unless a longer run is needed for a reliable answer. Never skip a test or check to save time, never run two audio tests on the BTD 700 at once, and do not overload the PC. Before deleting anything you did not create, look at what it contains.
Put downloaded third-party""")
open(p,'w',encoding='utf-8',newline='\n').write(s)
