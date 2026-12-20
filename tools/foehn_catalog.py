"""Compile the v1.2 card table. QA candidates are an explicit allowlist."""
import re
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
# Each group of comma-separated ids requires one owned or trainable model.
# A second group after + is mandatory. @ is an available support power.
needs="""
F C02 KNIGHT,KINGS
F C03 COVE,RAIL
F C06 KINGS,RAIL,DEVI,SYNC_N,DUPL,ZORB_N,BANE_N
F C07 JACKAL+KNIGHT,COVE,HUNTR,DEVI,KINGS,RAIL,BANE,BANE_N,SYNC,SYNC_N,ZORB,ZORB_N,CLAIR,DUPL
F C12 @SpinbladeSpecial
F C13 FASPIN,@SpinbladeSpecial+SWPR,RACC,COON,ORCIN,JACKAL,ROACH,PROME,DRACO
F C14 TERA+!air
F C15 TERA,MANTA,BANE,SHRIKE,PHNT,FASWPR
F C18 SWPR,FASWPR
F C19 @DecoyTeamSpecial
F C20 BUZZ,COND
F C22 FASONI,FAGUAR,FARAIL
F C23 FAFILDS,FACONFS
F C25 NMIN+FAREFN
F C26 SYNC,SYNC_N,@ReconSortieSpecial
F C27 KINGS,RAIL,DEVI,SYNC_N,DUPL,ZORB_N,BANE_N
F R03 JACKAL+KNIGHT,COVE,HUNTR,SYNC,ZORB
F R06 FASPIN,!spin
F R07 FASPIN,@SpinbladeSpecial
F R08 RACC,COON
F R10 TERA,MANTA,BANE,SHRIKE,PHNT,FASWPR
F R12 BUZZ,COND,VIPER,HURR,DIVER
F R15 HUNTR,DEVI,@DevourerSpecial
F R16 NMIN
F R17 @BlasticadeSpecial+FABTRC
F P02 FABARR+KNIGHT,COVE,HUNTR,SYNC,ZORB,BANE,CLAIR
F P03 FABARR+KNIGHT,COVE,HUNTR,BANE,SYNC,ZORB,CLAIR
F P04 FASPIN
F P09 MSA,FAMSA+TERA,SWPR,FASWPR
F P10 FAREPR
FH C01 CYCL
FH C02 JACKAL+COVE,RAIL
FH C04 SIBFIN,SICALI
FH C05 MEGA
FH C06 DIVER
FH C07 SHRAY
FH C08 CYCL,MEGA
FH C09 CONF
FH R01 CYCL
FH R02 JACKAL+KNIGHT,COVE,HUNTR,BANE,SYNC,ZORB,RAIL,KINGS
FH R04 SIBFIN+SICALI
FH R05 MEGA
FH R07 SHRAY
FH R08 @SignalJammerSpecial
FH R09 WASP
FH R10 CONF
FH P01 MEGA+@MegaarenaSpecial
FH P02 MEGA
FH P03 CYCL
FH P05 @SignalJammerSpecial
FH P06 SIBFIN,SICALI
FH P07 @BlackoutMissileSpecial
FH P08 MAD
FC C01 DRACO
FC C03 BUZZ,COND,VIPER,HURR,DRACOD,DIVER
FC C04 ZORB,ZORB_N
FC C05 TARCHIA
FC C06 HURR+!air
FC C07 VIPER
FC C09 EUREKA
FC R01 DRACO,DRACOD
FC R04 ZORB,ZORB_N
FC R05 HURR+BUZZ,COND,VIPER
FC R06 VIPER
FC R07 @KnightfallSpecial
FC R08 ORCIN,FAORCI
FC R09 EUREKA
FC P01 DRACO
FC P03 HURR+BUZZ,COND,VIPER,DRACOD,DIVER
FC P06 @KnightfallSpecial
FC P08 @HarbingerSpecial
FC P09 EUREKA
FC P10 EUREKA
FC P11 TARCHIA
FL C01 ROACH
FL C03 BANE,BANE_N
FL C04 GHTNK
FL C05 PROME
FL C06 SWPR,FASWPR
FL C07 FACOAT
FL C08 BOID,FABOID
FL C09 URAGAN
FL R02 ROACH,PROME+KINGS,RAIL,DEVI,SYNC_N,DUPL,ZORB_N,BANE_N
FL R03 BANE,BANE_N+ROACH,PROME
FL R04 GHTNK
FL R05 PROME
FL R06 @SweeperDropSpecial
FL R08 @BoidBlitzSpecial,@MADMineSpecial
FL R09 URAGAN
FL P03 GHTNK
FL P04 BANE,BANE_N
FL P05 FAAVAL
FL P06 BOID,FABOID
FL P09 PROME
FL P10 PROME
FL P11 URAGAN
FL P12 URAGAN
"""
def key(a,b): return 'HX_'+a+'_V1'+b[0]+'_'+b[1:]
gates={key(a,b):s for a,b,s in (line.split() for line in needs.splitlines() if line)}
# Model-specific modifiers go through the existing stat pipeline.
mods="""
F C03 RAIL SpeedFlat=2
F C06 KINGS,RAIL,DEVI,SYNC_N,DUPL,ZORB_N,BANE_N DamageTakenBP=8000
F C12 - PowerIds=SpinbladeSpecial PowerCooldownBP=6500
F C20 BUZZ,COND HealthBP=12500
F C22 FASONI,FAGUAR,FARAIL RangeAdd=1
F C23 FAFILDS,FACONFS PriceBP=6000
F P02 - ActiveSkill=ReverseSync ActiveCooldown=900
F C26 SYNC,SYNC_N SpeedBP=13000 PowerIds=ReconSortieSpecial PowerCooldownBP=6000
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
FC R01 DRACOD HealthBP=15000
FC R06 VIPER BuildTimeBP=8500
FC R07 FADROP HealthBP=15000 PowerIds=KnightfallSpecial PowerPriceBP=6000
FC R09 EUREKA PriceBP=7500 BuildTimeBP=7500
FC P06 FADROP HealthBP=15000
FC P08 HARB HealthBP=20000 PowerIds=HarbingerSpecial PowerChargesAdd=2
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
qa={key(a,b) for a,line in {
 'F':'C02 C03 C06 C07 C12 C13 C14 C15 C18 C19 C20 C22 C23 C25 C26 C27 R03 R06 R07 R08 R10 R12 R15 R16 R17 P02 P03 P04 P09 P10',
 'FH':'C01 C02 C04 C05 C06 C07 C08 C09 R01 R02 R04 R05 R07 R08 R09 R10 P01 P02 P03 P05 P06 P07 P08',
 'FC':'C01 C03 C04 C05 C06 C07 C09 R01 R04 R05 R06 R07 R08 R09 P01 P03 P06 P08 P09 P10 P11',
 'FL':'C01 C03 C04 C05 C06 C07 C08 C09 R02 R03 R04 R05 R06 R08 R09 P03 P04 P05 P06 P09 P10 P11 P12',
}.items() for b in line.split()}
def render(test=False):
    rows=[]
    for line in next((ROOT/'docs').glob('15_*.md')).read_text('utf8').splitlines():
        if line.startswith('| `HX_'):
            rows.append([x.strip().replace('`','').replace('**','') for x in line.split('|')[1:5]])
    names={name:id for id,name,_,_ in rows}
    assert len(rows)==len(gates)==97 and set(gates)==set(names.values()) and qa==set(gates)
    sections=[]
    for id,name,relation,text in rows:
        _,pool,tier,_=id.split('_')
        rarity={'C':'Common','R':'Rare','P':'Prismatic'}[tier[-1]]
        faction={'F':'Faction:Foehn','FH':'SubFaction:Guild1','FC':'SubFaction:Guild2','FL':'SubFaction:Guild3'}[pool]
        if id=='HX_F_V1P_04':
            text=text.replace('分别开启两座己方旋塔','选中旋塔按部署键（默认 D）开关，开启两座')
        ls=[f'[{id}]','Name='+name,'Summary='+text,'Rarity='+rarity,'Pool='+faction,'Effect=Data','FoehnNeeds='+gates[id]]
        if not test or id not in qa or id=='HX_F_V1C_27': ls.append('Deferred=1')
        if '推荐←' in relation: ls.append('BranchOf='+names[relation.split('←')[1].split('（')[0].strip()])
        if '互斥组' in relation: ls.append('ExcludeGroup='+re.search(r'互斥组\s*(\w+)',relation)[1])
        ls.extend(data.get(id,[]))
        sections.append('\n'.join(ls))
    return '\n\n'.join(sections)+'\n'
if __name__=='__main__':
    import argparse
    ap=argparse.ArgumentParser()
    ap.add_argument('--test-output',type=Path)
    target=ap.parse_args().test_output
    config=ROOT/'config/HEXCore.ini'
    if target and target.resolve()==config.resolve():
        ap.error("Choose a separate output for the QA configuration")
    prefix, _, current=config.read_text('utf8').partition('[HX_F_V1C_02]')
    if any(not m.startswith(('HX_F_V1','HX_FH_V1','HX_FC_V1','HX_FL_V1'))
           for m in re.findall(r'^\[([^]]+)\]',current,re.M)):
        ap.error("Unexpected non-Foehn sections after the generated catalog")
    base=prefix.rstrip()
    (target or config).write_text(base+'\n\n'+render(bool(target)),'utf8')
    print('Foehn:',len(gates),'QA:',len(qa-{'HX_F_V1C_27'}))
