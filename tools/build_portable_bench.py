"""Build the optional Windows x64 test kit after make_release.cmd."""
import argparse
import difflib
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

import perf_pure as pp
from portable_bench import BASE, MAP

ROOT=Path(__file__).resolve().parents[1]
EXPECTED='126cc8df6e5ccba84d834dd9148896fd6992256526aae0a1deed846f47b5c789'


def setup(game, package):
    base=(game/BASE).read_text(encoding='latin1')
    spawn=(game/'spawnmap.ini').read_text(encoding='latin1')
    with tempfile.TemporaryDirectory() as folder:
        target=Path(folder)/MAP
        pp.build_dense_map(spawn,target)
        if pp.pl.sha256_file(target)!=EXPECTED:
            raise ValueError('Use the calibrated challenge 10 spawnmap.ini')
    a,b=base.split('\n'),spawn.split('\n')
    ops=difflib.SequenceMatcher(None,a,b,autojunk=False).get_opcodes()
    changes=[[i,j,b[k:l]] for op,i,j,k,l in ops if op!='equal']
    if len(json.dumps(changes))>15000:
        raise ValueError('Unexpected map delta')
    return dict(package=pp.pl.sha256_file(package),game=pp.pl.sha256_file(game/'gamemd.exe'),
                base=hashlib.sha256(base.encode('latin1')).hexdigest(),changes=changes,map=EXPECTED)


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('--game',type=Path,default=pp.pl.DEFAULT_GAME)
    ap.add_argument('--output',type=Path,default=ROOT/'work/portable')
    ap.add_argument('--reference',type=Path,help='Use the previously calibrated setup.json')
    args=ap.parse_args()
    root=args.output.resolve()
    kit=root/'MOTest'
    kit.mkdir(parents=True,exist_ok=True)
    subprocess.run([sys.executable,'-m','PyInstaller','--clean','--noconfirm','--onedir','--noupx',
                    '--name','runner','--workpath',str(root/'pybuild'),'--specpath',str(root),
                    '--distpath',str(kit),str(ROOT/'tools/portable_bench.py')],check=True)
    package=ROOT/'build/release/MO-Hextech.zip'
    data=json.loads(args.reference.read_text(encoding='utf8')) if args.reference else setup(args.game,package)
    data['package']=pp.pl.sha256_file(package)
    (kit/'runner/setup.json').write_text(json.dumps(data),encoding='utf8')
    shutil.copy2(package,kit/package.name)
    for key,mode in [('01-Pure','pure'),('02-Optimized','optimized'),('03-RenderOff','renderOff')]:
        script=f'''@echo off
setlocal
chcp 65001 >nul
"%~dp0runner\\runner.exe" {mode} %1
set rc=%errorlevel%
pause
exit /b %rc%
'''
        (kit/(key+'.cmd')).write_text(script,encoding='ascii')
    (kit/'使用说明.txt').write_text("""心灵终结密战测试  |  Windows 10/11 x64

1. 完整解压到游戏以外的简短英文路径，例如 D:\\MOTest。不要从压缩包内运行。要有写入权限，建议与游戏同盘，跨盘复制需要额外磁盘空间。
2. 本机须有同版心灵终结，已正常运行过一次，保留原版挑战 10 地图。无需安装 Python、插件或管理员权限。请关闭游戏和客户端，使用相同分辨率和电源设置。
3. 双击 01-Pure.cmd，将游戏目录拖入黑色窗口，回车。也可直接将游戏目录拖到脚本图标。先等这一局自动退出，再双击 02-Optimized.cmd。最后运行 03-RenderOff.cmd，测同一插件关闭 FastBlit 和 VoxelRuns 的表现。选错时删除 game-path.txt 重新选择。
4. 每次运行一局。前台等待约 2 分钟，慢机可能更久。不要操作游戏或切换窗口。纯净组只加载 Ares 和 CnCNet，优化组另加载本包 HEXCore 与 MOExperience，FastBlit、VoxelRuns 取离线默认值。内层 MO-Hextech.zip 是运行输入，请勿改名或展开覆盖游戏。
5. 将 Results 下同一组的 zip 发回。每次自动累积，无需发游戏目录。可按 01、02、03、03、02、01 顺序增加样本。未出现有效成绩时请记录报错，检查系统版本、地图、目录和磁盘空间。
6. 使用外部只读逻辑帧采样，统计 560～800 帧。逻辑帧率不等于显示器刷新率。结果包括 CPU/GPU 型号、驱动、内存、系统版本、画面设置、文件校验值、战区计数和帧时间。新版每轮采样间隔约 1 ms，插件组另记地图和帧间耗时，纯净组无此数据。请勿与旧版合并计分。只在本地保存，不自动上传。结果中不包含游戏目录或原始日志。更换机器时使用全新解压的工具。
""",encoding='utf-8-sig')
    # Only package distribution files. Never ship local results or game-path.txt.
    with zipfile.ZipFile(root/'MOTest.zip','w',zipfile.ZIP_DEFLATED) as z:
        for p in kit.rglob('*'):
            if p.is_file() and (p.relative_to(kit).parts[0]=='runner' or
                    p.relative_to(kit).as_posix() in ('01-Pure.cmd','02-Optimized.cmd','03-RenderOff.cmd','使用说明.txt','MO-Hextech.zip')):
                z.write(p,p.relative_to(root))
    print(root/'MOTest.zip')


if __name__=='__main__':
    main()
