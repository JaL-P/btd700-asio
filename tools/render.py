import sys, fitz
d=fitz.open(sys.argv[1])
for i,p in enumerate(d,1):
    p.get_pixmap(dpi=130).save(f"{sys.argv[2]}/page-{i:02d}.png")
    print(i,len(p.get_images()),"images",len(p.get_drawings()),"drawings")
