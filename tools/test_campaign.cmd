@echo off
setlocal EnableExtensions
set "GAME_DIR=%~f1"
pushd "%~dp0.." || exit /b 1
call tools\build_core.cmd || goto fail
for %%t in (campaign_storage mission_health mission_mining mission_production mission_tactics mission_universal mission_allies mission_forces mission_combat mission_world campaign_roster) do (
    call tools\test_%%t.cmd || goto fail
)
python -X utf8 -B tools\test_campaign_audit.py || goto fail
python -X utf8 -B tools\card_pool_audit.py || goto fail
if not defined GAME_DIR goto done
python -X utf8 -B tools\generate_campaign_profiles.py "%GAME_DIR%" --check || goto fail
:done
echo [ok] Campaign checks passed. No game started.
popd
exit /b 0
:fail
popd
exit /b 1
