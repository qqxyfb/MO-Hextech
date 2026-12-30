"""Generate the Epsilon block before the separately generated Foehn catalog."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
POOLS = {"E": "Faction:Epsilon", "EP": "SubFaction:PsiCorps",
         "ES": "SubFaction:ScorpionCell", "EH": "SubFaction:Headquaters"}
RARITIES = {"普通": "Common", "稀有": "Rare", "炫彩": "Prismatic"}

# Model selectors apply to product queries only. PowerIds is independent.
MODS = """
E_MIND_01 YURI,YURIPR HealthBP=12500 PriceBP=9000
E_MIND_02 YAMPSI VisionBonus=2 PowerDrainBP=0 BuildTimeBP=5000 Value=13
E_MIND_03 YURI,YURIPR BuildTimeBP=8500 Value=50
E_MIND_04 - PowerIds=VisionSpecial PowerCooldownBP=6500 Value=6 Value2=7500 Value3=225
E_MIND_05 YURI,YURIPR MultiTargetAdd=1
E_MIND_06 YURI,YURIPR Value=30
E_MIND_07 YAPPET BuildTimeBP=7500 PowerIds=PsychicDominatorSpecial PowerCooldownBP=9000
E_MIND_08 - PowerIds=RageInductorSpecial PowerCooldownBP=8000 PowerDurationBP=12000 Value=25 Value2=1080
E_MIND_09 - PowerIds=PsychicDominatorSpecial PowerCooldownBP=9000
E_MIND_10 - PowerIds=PsychicDominatorSpecial PowerRangeAdd=3
E_MIND_11 - PowerIds=PsychicDominatorSpecial PowerRangeAdd=2 Value=1500
E_MIND_12 - Value=50
E_GENE_01 BRUTE,SAVG HealthBP=12000 Value=15
E_GENE_02 BRUTE PriceBP=7500 BuildTimeBP=7500 SpeedBP=12000
E_GENE_03 BRUTE,SAVG FirepowerBP=11500
E_GENE_04 VENOM HealthBP=12500 BuildTimeBP=8000 Value=7500
E_GENE_08 NACLON PriceBP=5000 BuildTimeBP=5000 Value=30
E_GENE_09 NACLON BuildLimitAdd=1
E_GENE_12 HXDNOA UnlockModels=HXDNOA Value=800 Value2=600 Value3=1500 Value4=100
E_GENE_10 BRUTE,SAVG HealthBP=12500
E_GENE_11 BRUTE,SAVG Value=40
E_TOX_01 VIRUS,DUNE HealthBP=12500 Value=2000
E_TOX_02 VIRUS,DUNE PriceBP=7500 BuildTimeBP=7500 Value=90 Value2=12000 Value3=8000
E_TOX_03 VIRUS HealthBP=12500 Value=225
E_TOX_04 KAOS HealthBP=13000
E_TOX_05 KAOS PriceBP=7500 BuildTimeBP=7500 SpeedBP=12500
E_TOX_06 KAOS HealthBP=11500 Value=2 Value2=150 Value3=50
E_TOX_07 DUNE Value=25 Value2=75 Value3=40
E_STL_01 YARIFT,QUAD,YAQUAD HealthBP=15000 PowerIds=IllusionSpecial PowerPriceBP=6000 PowerCooldownBP=6000 Value=2 Value2=10
E_STL_03 YARIFT,QUAD,YAQUAD Value=8500 Value2=5000 Value3=30
E_STL_04 YMIN,YMON HealthBP=11500
E_STL_05 YMIN,YMON SpeedBP=12500 Value=15000
E_STL_06 BLIGHT PriceBP=8000 Value=8 Value2=8000
E_STL_07 BLIGHT HealthBP=12000 Value=150 Value2=25
E_STL_08 BLIGHT Value=3 Value2=450 Value3=2
E_STL_09 DISK HealthBP=12000 Value=2
E_STL_10 BASIL HealthBP=13000 Value=35 Value2=90
E_STL_12 DRIL HealthBP=13000 Value=90 Value2=75 Value3=450
E_STL_11 - Value=450 Value2=75 Value3=6
E_BLD_01 NATBNK,NATBNKK HealthBP=14000 Value=25
E_BLD_02 - PowerIds=RegenDrugsSpecial,WonderDrugsSpecial PowerCooldownBP=7500 Value=50
E_BLD_03 SMIN,YAMREF HealthBP=12500
E_BLD_04 HXYAROCK UnlockModels=HXYAROCK,HXLUNR,HXGRAV Value=1000 Value2=900 Value3=450 Value4=800
E_BLD_05 HXCAE02 UnlockModels=HXCAE02 BuildLimitAdd=4 Value=2000 Value2=900
E_DEF_01 YAGGUN,YTNK Value=25
E_DEF_02 - PowerIds=PsychicFlashSpecial PowerPriceBP=5000 PowerCooldownBP=7500 Value=6000
E_DEF_03 YAHADE,YARAIL PriceBP=7000 BuildTimeBP=7000 Value=70
E_ECO_03 YAPOWR Value=12000 CompletePassengers=YDOG,YDOG,YDOG,YDOG,YDOG
E_INF_01 HARP Value=20 Value2=30
EP_TNK_01 LTNK HealthBP=11500 Value=7000
EP_TNK_02 LTNK BuildTimeBP=8500 Value=20 Value2=80 Value3=450
EP_TNK_03 LTNK SpeedBP=12500 Value=80 Value2=100 Value3=12
EP_TNK_04 LTNK PriceBP=8500 Value=6500 Value2=60 Value3=150 Value4=35
EP_CTRL_01 YURIPR,MIND,YAPSYT Value=10 Value2=15 Value3=60
EP_CTRL_02 YURIPR,MIND SpeedBP=12000 Value=50 Value2=900 Value3=1800
EP_CTRL_03 YURIPR,MIND,YAPSYT MultiTargetAdd=2
EP_CTRL_04 YURIPR,MIND,YAPSYT HealthBP=11500 Value=150
EP_CTRL_05 YURIPR,MIND,YAPSYT Value=50
EP_MAG_01 TELE HealthBP=12500 BuildTimeBP=7500
EP_MAG_02 TELE RangeAdd=1 PriceBP=8000
EP_MAG_03 TELE Value=3 Value2=6000 Value3=11500 Value4=150
EP_GRAV_01 REPU HealthBP=14000 BuildTimeBP=8000 Value=120
EP_GRAV_02 REPU PriceBP=7500 Value=3 Value2=6000 Value3=150 Value4=7000
EP_RAID_01 MARA,MARAW HealthBP=12500 PriceBP=8500 Value=5000
EP_RAID_02 MARA,MARAW FirepowerBP=12000 Value=30
EP_HELI_01 YAHCR PriceBP=8500 Value=2500 Value2=7000
EP_HELI_02 YAHCR BuildTimeBP=7500 Value=3000 Value2=6000
EP_HELI_03 YAHCR RangeAdd=1 Value=10000 Value2=2
EP_TOWER_01 YAPSYT HealthBP=12500 Value=12 Value2=120
EP_LIBRA_01 LIBRA,LIBRC HealthBP=12500 PowerIds=LibraCloneSpecial PowerPriceBP=8000 Value=8000
EP_LIBRA_02 - PowerIds=LibraCloneSpecial PowerCooldownBP=7000 PowerCountAdd=3 Value=50 Value2=1800
EP_LIBRA_03 LIBRC HealthBP=15000 FirepowerBP=15000 Value=6 Value2=20
EP_LIBRA_04 LIBRA BuildTimeBP=7500 HealthBP=12500 Value=6 Value2=1800
EP_LIBRA_05 LIBRA FirepowerBP=12000 Value=900 Value2=2700 Value3=150 Value4=80 Value5=16 Value6=5
EP_FIELD_01 - Value=150 Value2=30
EP_YURI_01 YURIX UnlockModels=YURIX BuildLimitAdd=1 HealthBP=15000
ES_TNK_01 QTNK PriceBP=8000 BuildTimeBP=8000
ES_TNK_02 QTNK FirepowerBP=11000 DeathRefundBP=1000
ES_TNK_03 QTNK BuildTimeBP=8500 HealthBP=12500 Value=13000 Value2=225
ES_BURA_01 PLAG PriceBP=8500 FirepowerBP=12000
ES_BURA_02 PLAG ReloadBP=8500 BuildTimeBP=8000 HealthBP=12000 Value=8000 Value2=150
ES_BURA_03 PLAG RangeAdd=1 Value=150
ES_OXI_01 COYO,COYOW HealthBP=13000 Value=60 Value2=25
ES_HAVOC_01 SCRG HealthBP=12000 PriceBP=8000
ES_HAVOC_02 SCRG RangeAdd=1 FirepowerBP=12000
ES_HAVOC_03 SCRG HealthBP=12500 BuildTimeBP=8000 Value=40
ES_HIJACK_01 - PowerIds=HijackersSpecial PowerPriceBP=6500 PowerCountAdd=2 Value=30 Value2=20
ES_TRIKE_01 TRIKE,TRIKE2 HealthBP=12500 Value=35 Value2=90 Value3=180
ES_TRIKE_02 TRIKE,TRIKE2 PriceBP=7500 Value=30 Value2=7000 Value3=60
ES_TRIKE_03 TRIKE,TRIKE2 BuildTimeBP=7000 Value=85 Value2=225 Value3=90 Value4=35
ES_FAKE_01 XPCV,YACXST,YATXCH,YAPPXT PriceBP=6000 Value=2
ES_MINE_01 YATUNL,YAKAOS HealthBP=14000 PowerIds=TickTrapSpecial PowerPriceBP=7000 Value=75
ES_MORA_01 UNDER HealthBP=12500 Value=50
ES_MORA_02 UNDER BuildTimeBP=7500 PriceBP=7500 FirepowerBP=12000 SpeedBP=12000
ES_MORA_03 UNDER HealthBP=13000
ES_MORA_04 UNDER Value=50 Value2=10
ES_TYR_01 SCAV PriceBP=7500 Value=20
ES_TYR_02 SCAV HealthBP=12000 Value=75 Value2=7500 Value3=5000
ES_TYR_03 SCAV BuildTimeBP=7500 HealthBP=12000
ES_ARSO_02 - PowerIds=ToxicStrikeSpecial PowerCountAdd=2 PowerCooldownBP=7500 Value=4 Value2=7000 Value3=450
ES_RASH_01 RHAD UnlockModels=RHAD PriceBP=15000 Value=1050 HealthBP=15000
ES_SERUM_01 - TargetTags=infantry
EH_TNK_01 STNK HealthBP=12000 CompletePassengers=INIT
EH_TNK_02 STNK BuildTimeBP=7500 CompletePassengers=DUNE
EH_MIRAGE_01 SHADOW,SHADOWF HealthBP=11500 Value=450 Value2=75 Value3=2 Value4=80
EH_MIRAGE_02 SHADOW,SHADOWF PriceBP=8000 Value=75 Value2=25 Value3=20
EH_MIRAGE_03 SHADOW,SHADOWF BuildTimeBP=7500 Value=15
EH_GENE_01 YAVNMMS PriceBP=6000 Value=30 Value2=225
EH_NIGHT_01 STALKER HealthBP=12000 Value=8000
EH_NIGHT_02 STALKER SpeedBP=12000 Value=35 Value2=15 Value3=120 Value4=4
EH_NIGHT_03 STALKER BuildTimeBP=8000 Value=3 Value2=225 Value3=3 Value4=7500
EH_SUPP_01 RUINER HealthBP=12500 PowerIds=RuinerSpecial PowerPriceBP=7000 Value=15
EH_COLOSSUS_01 DEVO,DEVOD PriceBP=8500 Value=1000 Value2=110
EH_COLOSSUS_02 DEVO,DEVOD HealthBP=12000 BuildTimeBP=8000 OnHitStatus=slow OnHitStatusValueBP=8000 OnHitStatusDuration=75
EH_COLOSSUS_03 DEVOD RangeAdd=2 FirepowerBP=15000
EH_COLOSSUS_04 DEVO FirepowerBP=12500
EH_ILK_01 GOTTER Value=350 Value2=300
EH_ILK_02 GOTTER HealthBP=12500 SplashAdd=1
EH_ILK_03 GOTTER PriceBP=5000 BuildTimeBP=5000 HealthBP=3000 FirepowerBP=2500 RangeAdd=-1
EH_ILK_04 GOTTER SpeedBP=12500 FirepowerBP=11500 Value=15 Value2=12000 Value3=6 Value4=25
EH_BLAST_01 - PowerIds=MutationSpecial PowerCooldownBP=7000 Value=25
EH_LARIN_01 ASSN HealthBP=12000 PriceBP=8500 BuildTimeBP=8500
EH_LARIN_02 ASSN ReloadBP=8000 Value=12500 Value2=8000 Value3=450
EH_LARIN_03 ASSN HealthBP=14000
EH_LARIN_04 ASSN FirepowerBP=12500 Value=4000 Value2=150 Value3=10 Value4=5
EH_BARRIER_01 - PowerIds=KineticBarrierSpecial PowerCooldownBP=7500 Value=25 Value2=720
EH_HADES_01 HEPH UnlockModels=HEPH Value=3000 Value2=3600 Value3=16 Value4=4000
E_T4_01 - RequiresBuildable=TRACTOR
E_T4_02 - RequiresBuildable=WORMQ Value=10 Value2=80
E_T4_03 - RequiresBuildable=SEIZER Value=60 Value2=5
E_T4_04 - RequiresBuildable=SALA Value=40 Value2=6
E_SPACE_01 HXCBRIS UnlockModels=HXCBRIS Value=500 Value2=1350
E_DHAND_01 HXDHANDL,HXDHANDR UnlockModels=HXDHANDL,HXDHANDR Value=2000 Value2=1200 Value3=2000
"""


def render():
    mods = {}
    for line in MODS.strip().splitlines():
        key, model, *fields = line.split()
        mods["HX_" + key] = (["TargetModels=" + model] if model != "-" else []) + fields
    rows = []
    for line in next((ROOT / "docs").glob("14_*.md")).read_text("utf8").splitlines():
        if line.startswith("### ") and line[4:6] in RARITIES:
            rarity = RARITIES[line[4:6]]
        if line.startswith("| `HX_"):
            rows.append(([part.strip().replace("`", "") for part in line.split("|")[1:5]], rarity))
    names = {row[1]: row[0] for row, _ in rows}
    if len(rows) != len(names) or set(names.values()) != set(mods):
        raise ValueError("Epsilon card names or IDs do not match the modifier table")
    sections = []
    for (key, name, relation, summary), rarity in rows:
        pool = POOLS[key.split("_")[1]]
        lines = [f"[{key}]", "Name=" + name, "Summary=" + summary, "Rarity=" + rarity,
                 "Pool=" + pool, "Effect=Data"]
        if "←" in relation:
            parents = relation.split("←", 1)[1].split("（")[0].split("+")
            field = "PrereqAny" if "任选" in relation else "Prereq"
            lines.append(field + "=" + ",".join(names[n.strip()] for n in parents))
        if group := re.search(r"互斥组\s*(\w+)", relation):
            lines.append("ExcludeGroup=" + group[1])
        for conflict in re.findall(r"(?:互斥[：:]|Exclude)([^）]+)", relation):
            lines.append("Exclude=" + names[conflict.strip()])
        sections.append("\n".join(lines + mods[key]))
    return "\n\n".join(sections)


if __name__ == "__main__":
    config = ROOT / "config/HEXCore.ini"
    before, marker, foehn = config.read_text("utf8").partition("[HX_F_V1C_02]")
    prefix, _, old = before.partition("[HX_E_MIND_01]")
    if not marker or re.search(r"^\[(?!HX_E(?:P|H|S)?_)", old, re.M):
        raise ValueError("Unexpected catalog boundaries")
    content = prefix.rstrip() + "\n\n" + render() + "\n\n" + marker + foehn
    config.write_bytes(content.replace("\n", "\r\n").encode("utf8"))
