"""Regenerate the indexed in-game emblems and a preview using Pillow."""
from pathlib import Path
from PIL import Image, ImageDraw
from math import sin, cos, pi

root = Path(__file__).resolve().parents[1]
atlas = Image.new("RGB", (600, 1680), "#081320")
styles = ["#081320","#112b41","#31617a","#58cdee","#f0fbff","#ffc868","#f07142","#61ecaf"]
icons = []
def poly(points, ink=3):
    d.polygon(points, ink)
def line(points, ink=4, width=2):
    d.line(points, ink, width, joint="curve")
def box(x,y,w,h,ink=3):
    d.rectangle((x,y,x+w-1,y+h-1), ink)
def disk(x,y,r,ink=3):
    d.ellipse((x-r,y-r,x+r,y+r), ink)
def gem(x,y,r,ink=5):
    poly([(x,y-r),(x+r,y),(x,y+r),(x-r,y)],ink)
    poly([(x,y-r),(x,y+r),(x-r,y)],4)
def shield(x,y,r,ink=3):
    for k,c in [(r,ink),(r-3,1)]:
        poly([(x,y-k),(x+k,y-k//2),(x+k-2,y+k//2),(x,y+k),(x-k+2,y+k//2),(x-k,y-k//2)],c)
def cross(x,y):
    box(x-2,y-6,5,13,7);box(x-6,y-2,13,5,7)
def chevron(y,c):
    poly([(4,y),(16,y+6),(27,y),(27,y+5),(16,y+11),(4,y+5)],c)
def clock(x,y,r):
    disk(x,y,r,5);disk(x,y,r-2,1);line([(x,y-r+4),(x,y),(x+4,y+3)])
def battlement():
    for x in (4,13,22):box(x,7,6,8,4)
    box(4,13,24,14,3);box(6,17,20,10,2);box(13,20,6,7,1)
    line([(5,14),(26,14)])
def star(x,y,r,ink):
    poly([(x+round(sin(i*pi/5)*r*(.46 if i%2 else 1)),y-round(cos(i*pi/5)*r*(.46 if i%2 else 1))) for i in range(10)],ink)
def coin(x,y):
    disk(x,y,7,6);disk(x,y-2,7,5);disk(x,y-2,5,1);gem(x,y-2,3)
def tread():
    box(4,19,24,7,3);box(6,20,20,5,1)
    for x in (8,13,18,23): disk(x,22,1,4)
def tag():
    poly([(4,8),(17,8),(28,19),(17,29),(4,17)],5)
    disk(9,13,2,1);line([(13,21),(20,16)],1)
def card(x,y,c):
    box(x,y,14,19,c);box(x+2,y+2,10,15,1);gem(x+7,y+9,4,c)
def build(key):
    if key=="资":coin(11,16);coin(21,12);coin(18,23)
    if key=="产":tread();box(8,11,17,7,4);line([(19,7),(24,12),(29,7)],5,3)
    if key=="训":tag();chevron(2,3)
    if key=="兵":disk(13,11,6,4);poly([(3,27),(5,19),(13,16),(22,20),(24,27)],3);disk(23,22,8,1);cross(23,22)
    if key=="甲":shield(16,16,13);cross(16,15)
    if key=="翼":
        poly([(15,3),(17,3),(19,13),(29,19),(29,22),(18,19),(18,24),(23,27),(23,29),(16,27),(9,29),(9,27),(14,24),(14,19),(3,22),(3,19),(13,13)],4)
        line([(16,9),(16,23)],3);cross(24,9)
    if key=="建":
        poly([(3,27),(3,11),(10,6),(10,13),(18,7),(18,13),(25,8),(26,27)],3)
        for x in (5,10,15):box(x,17,3,6,1)
        clock(22,21,8)
    if key=="锐":chevron(16,3);chevron(10,4);star(16,9,8,5)
    if key=="速":battlement();clock(21,20,10)
    if key=="防":battlement();shield(16,20,10,5);gem(16,19,4)
    if key=="固":box(5,10,12,17);box(11,4,12,23,4);box(14,7,6,20,2);cross(22,22)
    if key=="图":
        for r,c in [(13,3),(11,1),(8,2),(6,1)]: disk(16,16,r,c)
        poly([(16,16),(16,4),(25,8)],7);line([(16,16),(25,8)]);disk(11,20,2,5);disk(21,21,1,7)
    if key=="抽":card(4,5,3);card(13,9,4);line([(4,23),(9,28),(13,28)],5)
    if key=="闪":
        for y in (11,16,21):line([(3,y),(11,y)],3)
        poly([(17,3),(28,3),(19,13),(27,13),(10,29),(14,18),(8,18)],5)
        line([(18,4),(12,15),(18,15)],4)
    if key=="重":tread();shield(16,12,10,4);gem(16,12,5,3)
    if key=="援":
        poly([(3,12),(6,6),(12,3),(20,3),(26,6),(29,12)],4)
        poly([(11,12),(15,3),(17,3),(21,12)],3)
        for x in (4,15,27):line([(x,13),(16,24)],3)
        box(10,20,13,9,5);box(15,20,3,9,6)
    if key=="债":
        box(5,4,18,23,4);box(7,6,14,19,2)
        for y in (9,13,17):box(9,y,10,2,4)
        coin(22,22)
    if key=="选":card(3,8,3);card(15,8,3);star(16,14,14,5);star(16,14,7,4)
    if key=="侦":
        poly([(2,16),(10,8),(21,8),(30,16),(21,24),(10,24)],4)
        disk(16,16,9,3);disk(16,16,6,1);gem(16,16,4,7)
    if key=="铸":card(4,9,3);card(14,7,4);star(17,9,9,5)
    if key=="炼":gem(16,17,11,7);star(22,8,7,5);star(7,22,4,4)
    if key=="补":box(5,12,22,14,3);box(5,14,22,2,1);box(14,10,4,16,4);gem(16,9,6)
    if key=="师":poly([(4,8),(11,16),(16,5),(21,16),(28,8),(25,24),(7,24)],5);gem(16,18,5,3);box(8,26,17,2,4)
    if key=="升":card(9,10,3);line([(6,14),(16,4),(26,14)],5,4);line([(16,5),(16,20)],4,3)
    if key=="赌":
        box(5,4,17,17,4);box(12,12,16,16,5)
        for x,y in [(9,8),(16,16),(24,16),(20,20),(16,24),(24,24)]:disk(x,y,1,1)
    if key=="运":tread();box(4,10,15,8,4);box(19,13,7,5);gem(10,9,6,7)
    if key=="疾":
        for x,c in [(4,3),(13,4),(21,5)]:line([(x,7),(x+7,16),(x,25)],c,4)
    if key=="电":shield(16,16,14,7);poly([(16,6),(22,6),(16,14),(22,14),(11,26),(14,17),(10,17)],5)
    if key=="赏":coin(12,20);coin(21,20);star(16,10,9,4)
    if key=="血":poly([(16,3),(25,18),(24,24),(16,29),(8,24),(7,18)],6);line([(11,19),(16,13),(21,19)],4,3)
    if key=="螳":tread();cross(16,12);line([(3,9),(8,16),(10,14)],5);line([(29,9),(24,16),(22,14)],5)
    if key=="魂":shield(15,15,13,5);cross(14,14);coin(22,23)
    if key=="拍":tread();clock(15,12,10)
    if key=="量":tread();coin(11,12);coin(21,12)
    if key=="批":tread();chevron(10,3);chevron(4,5)
    if key=="靶":
        for r,c in [(12,4),(9,1),(6,3),(3,5)]:disk(16,16,r,c)
        line([(16,3),(16,10)],5);line([(22,16),(29,16)],5)
    if key=="破":shield(16,16,12,3);line([(26,4),(13,17),(20,17),(9,28)],5,3)
    if key=="冠":tread();star(16,11,10,5);gem(16,11,4,4)
    if key=="医":disk(16,16,13,7);disk(16,16,10,1);cross(16,16)
    if key=="纳":tread();gem(16,11,9,7);cross(16,11)
    if key=="空":chevron(14,3);chevron(8,4);gem(16,9,6,5)
    if key=="众":
        for x,y,c in [(8,13,3),(24,13,3),(16,9,5)]:disk(x,y,4,c);box(x-4,y+5,9,10,c)
    if key=="钢":tread();box(6,10,15,8,4);box(19,10,10,3,5);chevron(3,3)
    if key=="兽":shield(16,16,14,5);tread();star(16,12,8,4)
    if key=="矿":gem(12,15,10,7);coin(21,21)
    if key=="财":coin(11,21);line([(6,16),(14,9),(20,13),(26,5)],7,3);coin(22,22)
    if key=="脉":gem(11,16,9,3);gem(21,16,9,7);star(16,9,5,5)
    if key=="箱":box(5,9,22,17,3);box(5,13,22,2,1);coin(16,17)
    if key=="降":poly([(3,13),(9,5),(16,3),(23,5),(29,13)],4);line([(5,13),(15,24),(27,13)],3);box(10,19,13,8,5)
    if key=="钟":clock(15,16,12);gem(23,9,6,5)
    if key=="预":disk(16,16,11,3);disk(16,16,8,1);star(16,16,8,4)
    if key=="核":
        for x,y in [(16,8),(9,21),(23,21)]:disk(x,y,6,5)
        disk(16,16,5,1);disk(16,16,3,6)
    if key=="耀":star(16,16,14,5);clock(16,16,8)
    if key=="爆":star(16,15,14,6);star(16,15,9,5);tread()
    if key=="翔":chevron(15,4);chevron(9,3);star(16,9,7,5)
    if key=="研":box(5,8,20,16,3);box(7,10,16,12,1);gem(15,16,7,7);star(23,8,6,5)
    if key=="逆":tread();line([(26,12),(21,6),(6,6),(11,11)],7,3);line([(6,6),(6,14)],7,3)
    if key=="镜":card(3,6,3);card(16,6,7);line([(16,3),(16,28)],5,2)
    if key=="数":
        box(8,8,16,16,3);box(11,11,10,10,3);gem(16,16,4,5)
        for i in (10,14,18,22):
            box(i,4,2,4,4);box(i,24,2,4,4);box(4,i,4,2,4);box(24,i,4,2,4)
    if key=="锁":
        box(11,5,3,10,5);box(18,5,3,10,5);box(11,5,10,3,5)
        box(8,14,16,13,4);box(15,18,3,5,7)
    if key=="权":
        disk(16,16,14,5);disk(16,16,11,1);star(16,16,9,5)
    if key=="械":
        disk(16,16,11,3)
        for bx,by in [(13,3),(13,23),(3,13),(23,13),(6,6),(22,6),(6,22),(22,22)]:box(bx,by,4,4,5)
        cross(16,16)
    if key=="稳":
        box(14,6,4,19,5);box(10,10,12,3,4)
        poly([(5,18),(8,25),(16,28),(24,25),(27,18),(22,19),(16,23),(10,19)],3)
        disk(16,5,4,5)
    if key=="摹":
        card(4,9,3);card(13,5,5)
        box(22,21,8,3,7);box(24.5,18.5,3,8,7)
    if key=="坦":
        box(4,18,24,7,3);box(8,12,15,7,4);box(20,13,10,3,5)
        for x in (7,12,17,22):disk(x,25,2,5)
    if key=="整":
        line([(8,24),(22,10)],4,4);line([(8,24),(22,10)],5,2)
        poly([(17,4),(26,4),(29,7),(23,13),(18,8)],5)
        disk(8,24,4,4);disk(8,24,2,1)
    if key=="步":
        line([(5,25),(25,6)],4,3);box(13,12,7,5,5);box(14,16,4,7,5)
        poly([(24,5),(30,3),(27,10)],7)
    if key=="包":
        box(5,11,22,17,4);box(12,6,8,6,5);box(13,7,6,4,3)
        cross(16,20)
    if key=="冰":
        for deg in (0,60,120):
            rad=deg*pi/180;dx=cos(rad)*11;dy=sin(rad)*11
            line([(16-dx,16-dy),(16+dx,16+dy)],4,2)
        star(16,16,5,5)
    if key=="徽":shield(16,16,13);gem(16,16,7)
for n,key in enumerate("资产训兵甲翼建锐速防固图抽闪重援债选侦铸炼补师升赌运疾电赏血螳魂拍量批靶破冠医纳空众钢兽矿财脉箱降钟预核耀爆翔研逆镜数锁权械稳摹坦整步包冰徽"):
    im=Image.new("P",(32,32));d=ImageDraw.Draw(im)
    poly([(16,0),(30,8),(30,24),(16,31),(1,24),(1,8)],2)
    poly([(16,2),(28,9),(28,23),(16,29),(3,23),(3,9)],1)
    build(key)
    rows=[''.join(str(im.getpixel((x,y))) for x in range(32)) for y in range(32)]
    icons.append('    {"'+key+'",\n'+'\n'.join('     "'+row+'"' for row in rows)+'},')
    im.putpalette([int(h[i:i+2],16) for h in styles for i in (1,3,5)])
    atlas.paste(im.convert("RGB").resize((96,96),Image.Resampling.NEAREST),(n%5*120+12,n//5*120+12))
(root/"src/hex/starfall/IconData.inc").write_text('// Generated by tools/draw_icons.py\n'+ '\n'.join(icons)+'\n',encoding="utf8")
(root/"build").mkdir(exist_ok=True)
atlas.save(root/"build/hex-icons.png")
