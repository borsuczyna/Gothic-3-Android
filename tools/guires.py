#!/usr/bin/env python3
"""Gothic 3 interface layout (gui.pak: resources/g3.gui.res, XML text): dialogs and their controls.

  python guires.py g3.gui.res                 list of dialogs (name, place, background picture, controls)
  python guires.py g3.gui.res "^IDD_VIEW_ITEM_2$"   the controls of the dialogs whose name matches

Places are "left,top,right,bottom" on a page of 1024 x 768, controls relative to their dialog.
"""
import sys,re
import xml.etree.ElementTree as ET
t=open(sys.argv[1],'rb').read().decode('cp1252')
t=t.replace('&','&amp;')
root=ET.fromstring(t)
def show(e,depth,maxd):
    a=e.attrib
    name=a.get('ResName','') ; cls=a.get('GUI.Window.Class','')
    extra=[]
    for k in ('GUI.Static.Bitmap','GUI.View.Bitmap','GUI.TabCtrl.Image.File','GUI.ProgressBar.Bitmap.Bar','GUI.ProgressBar.Bitmap.Track','GUI.Window.Name'):
        if a.get(k): extra.append(k.split('.')[-1]+'='+a[k])
    if e.tag=='window':
        print('  '*depth+f"{name or '-'} [{cls}] {a.get('GUI.Window.Placement','')} "+' '.join(extra))
    elif e.tag in ('image','item'):
        print('  '*depth+e.tag+' '+' '.join(f'{k.split(".")[-1]}={v}' for k,v in a.items()))
    if depth<maxd:
        for c in e: show(c,depth+1,maxd)
dl=root.find('dialogs')
if len(sys.argv)>2:
    for d in dl:
        if re.search(sys.argv[2],d.attrib.get('ResName','')): show(d,0,99)
else:
    for d in dl: print(d.attrib.get('ResName'),d.attrib.get('GUI.Window.Placement'),d.attrib.get('GUI.View.Bitmap',''),d.attrib.get('GUI.Static.Bitmap',''), len(list(d.iter('window'))))
