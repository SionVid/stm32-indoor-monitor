import csv
from pathlib import Path

stage = Path(__file__).resolve().parent

seqs=[
 ('气体短越限','manual',0,[51,62,63,61,53,52,50,49,48,46,45,46]),
 ('气体持续与恢复','manual',0,[51,60,62,64,66,68,58,55,54,53,51,50]),
 ('无效帧打断确认','manual',0,[64,65,None,64,64,63,62,61,56,55,54,53]),
 ('报警期间传感失效','manual',0,[61,62,62,64,64,None,None,58,54,54,54,54]),
 ('手动风扇请求','manual',1,[48,49,50,51,52,53,54,52,50,49,47,45]),
 ('自动风扇与温度告警','auto',0,[44,45,43,44,45,46,47,47,46,45,44,43])]
raw=[]; summary=[]
for name,mode,request,seq in seqs:
 active=False; count=0; entry=None; release=None
 for n,v in enumerate(seq,1):
  met=(v is not None and (v<=55 if active else v>=60))
  count=count+1 if met else 0
  if count==5:
   active=not active; count=0
   if active and entry is None: entry=n
   if not active and release is None: release=n
  thermal=name=='自动风扇与温度告警' and n>=4
  fan=not active and ((mode=='manual' and request) or (mode=='auto' and thermal))
  raw.append([name,n,(n-1)*200,mode,request,v,int(thermal),int(v is not None),count,int(active),int(fan)])
 summary.append((name,entry,release))
assert summary==[('气体短越限',None,None),('气体持续与恢复',6,12),('无效帧打断确认',8,None),('报警期间传感失效',5,None),('手动风扇请求',None,None),('自动风扇与温度告警',None,None)]
with (stage/'仿真逐帧数据.csv').open('w',encoding='utf-8-sig',newline='') as f:
 w=csv.writer(f);w.writerow(['情景','帧','时间_ms','模式','手动风扇请求','气体指数','温度告警输入','气体有效','切换计数','气体告警','台架风扇请求']);w.writerows(raw)

