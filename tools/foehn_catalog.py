"""Compile the v1.2 card table into the single test configuration."""
import re
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def key(a,b): return 'HX_'+a+'_V1'+b[0]+'_'+b[1:]
# Model-specific modifiers go through the existing stat pipeline.
mods="""
F C03 RAIL SpeedFlat=2
F C06 KINGS,RAIL,DEVI,SYNC_N,DUPL,ZORB_N,BANE_N DamageTakenBP=9000
F P03 KNIGHT,COVE,HUNTR,SYNC,CLAIR,ZORB,BANE PriceBP=11000
F C12 - PowerIds=SpinbladeSpecial PowerCooldownBP=6500
F C20 BUZZ,COND HealthBP=12500
F C22 FASONI,FAGUAR,FARAIL RangeAdd=1
F C23 FAFILDS,FACONFS PriceBP=6000
F P02 - ActiveSkill=ReverseSync ActiveCooldown=900
F C26 SYNC,SYNC_N SpeedBP=13000 PowerIds=ReconSortieSpecial PowerCooldownBP=6000
F C27 ADOG,DOG,ENGINEER,SENGINEER,FENGINEER UnlockModels=ADOG,DOG PriceBP=5000 BuildTimeBP=5000
F C28 KNIGHT,COVE PriceBP=8000 HealthBP=11000
F C29 KTNK,HOWI,HTK,ARMA UnlockModels=KTNK,HOWI,HTK,ARMA
F R18 KNIGHT,COVE BuildTimeBP=7000
F R19 BUZZ,COND PriceBP=8000
F R20 DESOR,EMPR UnlockModels=DESOR,EMPR
F R21 FACOMP,FACOMPAI HealthBP=12000 Value=300 Value2=15
F R22 - PowerIds=GreatTempestSpecial PowerCooldownBP=8500 PowerCountAdd=6 Value=9
F P12 YUNRU,RHAD,TANY UnlockModels=YUNRU,RHAD,TANY HealthBP=15000 BuildTimeBP=7500 Value=1050 Value2=15000 UnlockCards=HX_CN_YUN_01,HX_CN_YUN_02,HX_CN_YUN_03,HX_CN_YUN_04
F P13 BUZZ,COND FirepowerBP=12000 BuildTimeBP=8000
FH C01 CYCL PriceBP=7500 BuildTimeBP=7500
FH C04 SIBFIN,SICALI RangeAdd=1
FH C08 CYCL,MEGA DamageTakenBP=8000
FH R08 - PowerIds=SignalJammerSpecial PowerCooldownBP=7500
FH R09 WASP RangeAdd=1
FH R10 CONF RangeAdd=1
FH P01 FAAREN HealthBP=20000
FC C04 ZORB,ZORB_N ReloadBP=7500
FC C07 VIPER SpeedBP=12500
FC C09 EUREKA HealthBP=11500
FC C10 ROADR,ROADR2 HealthBP=12000 SpeedBP=11000
FC R01 DRACOD HealthBP=15000
FC R06 VIPER BuildTimeBP=8500
FC R07 FADROP HealthBP=15000 PowerIds=KnightfallSpecial PowerPriceBP=6000
FC R09 EUREKA PriceBP=7500 BuildTimeBP=7500
FC R10 ROADR,ROADR2 PriceBP=8500 BuildTimeBP=8500 ReloadBP=7000
FC P06 FADROP HealthBP=15000
FC P08 HARB HealthBP=20000 PowerIds=HarbingerSpecial PowerChargesAdd=2
FC P10 EUREKA RangeAdd=4
FC P12 ROADR,ROADR2 HealthBP=12000 SplashAdd=1
FL C01 ROACH FirepowerBP=11500
FL C03 BANE,BANE_N HealthBP=12500
FL C05 PROME SpeedFlat=1
FL C09 URAGAN HealthBP=11500 PriceBP=8500 BuildTimeBP=8500
FL R08 - PowerIds=BoidBlitzSpecial,MADMineSpecial PowerCooldownBP=5000
FL P03 GHTNK PriceBP=15000
FL P05 FAAVAL BuildLimitAdd=1
FL P11 URAGAN HealthBP=20000
FL P12 URAGAN HealthBP=7500
"""
data={key(a,b):(['TargetModels='+model] if model!='-' else [])+fields
      for a,b,model,*fields in (s.split() for s in mods.splitlines() if s)}
for number, model, extra in (
        (14, 'PHNT', ['Value=80', 'Value2=150', 'Value3=5']),
        (15, 'SEITAAD', ['TargetModels=SEITAAD', 'SpeedBP=12000', 'Value=30']),
        (16, 'ARCH', ['Value=20', 'Value2=5', 'Value3=5']),
        (17, 'RAMW', ['TargetModels=RAMW', 'RangeAdd=1', 'Value=50']),
):
    data[f'HX_F_V1P_{number}'] = ['RequiresBuildable=' + model] + extra
# Last Bastion-exclusive card whose historical ID keeps the shared F prefix.
POOL={'HX_F_V1C_18':'SubFaction:Guild3'}
def render():
    rows=[]
    for line in next((ROOT/'docs').glob('15_*.md')).read_text('utf8').splitlines():
        if line.startswith('| `HX_'):
            rows.append([x.strip().replace('`','').replace('**','') for x in line.split('|')[1:5]])
    names={name:id for id,name,_,_ in rows}
    assert len(rows)==114 and len(names)==114
    sections=[]
    for id,name,relation,text in rows:
        _,pool,tier,_=id.split('_')
        rarity={'C':'Common','R':'Rare','P':'Prismatic'}[tier[-1]]
        faction=POOL.get(id,{'F':'Faction:Foehn','FH':'SubFaction:Guild1','FC':'SubFaction:Guild2','FL':'SubFaction:Guild3'}[pool])
        ls=[f'[{id}]','Name='+name,'Summary='+text,'Rarity='+rarity,'Pool='+faction,'Effect=Data']
        if relation.startswith('前置（任选）←'):
            rhs=re.split('[（；]',relation.split('←',1)[1])[0].strip()
            ls.append('PrereqAny='+','.join(names[n.strip()] for n in rhs.split('+') if n.strip()))
        elif relation.startswith('前置←'):
            rhs=re.split('[（；]',relation.split('←',1)[1])[0].strip()
            ls.append('Prereq='+','.join(names[n.strip()] for n in rhs.split('+') if n.strip()))
        if '互斥组' in relation: ls.append('ExcludeGroup='+re.search(r'互斥组\s*(\w+)',relation)[1])
        ls.extend(data.get(id,[]))
        sections.append('\n'.join(ls))
    return '\n\n'.join(sections)+'\n'
if __name__=='__main__':
    config=ROOT/'config/HEXCore.ini'
    content = config.read_text('utf8')
    prefix, marker, current = content.partition('[HX_F_V1C_02]')
    if not marker:
        raise SystemExit("Missing Foehn catalog start [HX_F_V1C_02]")
    for line_no, line in enumerate(current.splitlines(), prefix.count('\n') + 1):
        section = re.match(r'^\[([^]]+)\]', line.lstrip())
        if section and not section[1].startswith(('HX_F_V1','HX_FH_V1','HX_FC_V1','HX_FL_V1')):
            raise SystemExit(f"HEXCore.ini:{line_no}: unexpected non-Foehn section [{section[1]}] after catalog start")
    base=prefix.rstrip()
    rendered=render()
    config.write_text(base+'\n\n'+rendered,'utf8')
    print('Foehn:',len(re.findall(r'^\[',rendered,re.M)))
