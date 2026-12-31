#pragma once

// R03-R06 adapter hooks. Called from entry hooks in third_party/starfall (src/Starfall.cpp and runtime scripts).
// Engine headers stay out of this header so it can be included from Starfall.cpp.

namespace HexRuntime {
void onStartScenarioRequest(const char* fileName, bool briefing, int campaignIndex);
void onLoadGameRequest(const char* fileName);
void onSaveGameRequest(const char* fileName);
void onPause();
void onResume();
bool beginPauseTick();
bool endPauseTick();
bool dispatchPauseNetwork();
bool dispatchPauseEvent(void* event);
bool dispatchPausePlans();
bool blockGameplayOrder(void* event);
void filterPauseKey(unsigned long* key);
void onFrame();
void barracksExit(void* door,void* product);
bool guidedBeacon(void* unit,void* target);
bool receiveDraft(void* event);
bool reactorBonus(const void* owner);
int adjustReactorOutput(const void* owner,const char* model,int output);
int adjustDrain(int drain,void* owner,void* building);
int reverseLicense(const void* owner,void* type,bool allowIfInProduction);
bool licensed(const void* owner,void* type);
bool hideHealth(const void* unit);
int buildLimit(const void* owner,void* type,int base);
// Returns 0 for normal CanCapture flow, 1 for an explicitly allowed Yurix capture.
// Negative denies, positive allows, zero delegates to the native checks.
int mindControlCanCapture(void* captureManager,void* target,unsigned entryStack);
void mindControlRestoreCapacity(unsigned entryStack);
void mindControlResetCapacity();
bool ammoActive();
bool replaceJaguarCrew(const void* unit);
bool ignoreVultureCloud(const void* particle,void* victim);
int adjustDamage(int amount,void* source,void* target,void* warhead,void* owner=nullptr);
bool engineerCaptureBlocked(const void* actor,const void* building);
bool spyInfiltrationBlocked(const void* actor,const void* building);
void cancelCaptureEntry(void* actor);
bool crushBlocked(const void* victim,const void* crusher);
bool occupyLethalBuilding(void* victim,void* warhead,void* owner,int damage,int health);
void* legionArmorWarhead(void* source,void* warhead);
bool tideGateOpen(void* wallOwner);
bool tideGatePass(void* mover,void* wallOwner);
bool tideGateImmune(void* victim,void* warhead,void* sourceHouse);
bool platformOnline(void* building);
bool phaseBeamActive(void* beam);
void observePhaseUninit(void* object);
void eagleKill(void* killer,void* victim);
bool powerBypass(void* superweapon);
bool damagePipelineActive(const void* warhead);
bool cardCloakable(const void* unit);
void cardStillAttack(void* unit);
void cardStillUncloak(void* unit,unsigned long returnAddress);
void onMindPaybackInput(void* unit,unsigned long key,void* warhead,void* attacker,void* sourceHouse,unsigned long callerReturn);
void onMindPaybackResult(unsigned long key);
void onBuildingProduced(void* building);
bool canSellTechBuildingWithoutBuildup(const void* building);
int adjustWeaponReload(const void* unit,int frames);
int minimumRange(const void* unit,int range);
int adjustWeaponRange(const void* unit,int range,const void* weapon=nullptr,int air=-1);
bool hasWeaponRangeModifier(const void* unit);
bool erasedSource(void* source);
bool suppressNuclearReactorDeath(void* source);
bool phaseErase(void* victim,void* killer);
bool phaseEraseIntercept(void* victim,void* attacker,void* warhead,int damage,int currentHealth);
bool airSlot(void* unit,void* target);
bool warpNearby(void* unit,short x,short y,int radius);
void prepareShot(void* unit,void* bullet,int slot);
void inheritSmokeSalvo(unsigned original,unsigned extra);
void notePassengerShot(void* unit,void* warhead);
int gunnerSlot(void* unit);
void foehnProjectile(void* projectile);
int beginFoehnImpact(void* projectile,unsigned frame);
void beginIronExplosion(void*,unsigned);
void endIronExplosion(unsigned);
void endFoehnImpact(unsigned frame);
int secondaryDamage(void* unit,void* projectile);
void* secondaryOrb(void* unit,void* projectile);
int extraShots(void* unit,int slot);
void onHealed(void* unit,int amount);
#if defined(HEX_GAP_DIAG) || defined(HEX_MOUNT_SUMMARY)
extern bool checkMountCards;
#endif
void* alliedMount(void* unit,int slot);
bool skipAuxiliaryStep(void* beam);
bool finishAuxiliary(void* beam);
void expireAuxiliary(void* unit,void* expired);
bool concealedFire(void* unit);
bool timeStopActive();
bool timeStopped(void* unit);
bool frozen(void* unit);
void alliedPower(void* power,const void* target);
void shotCommitted(void* unit);
int cometShards(void* projectile,int count);
int alliedSpread(void* projectile,int percent);
void alliedBlast(void* bullet,const void* coords);
void onLaunch(unsigned id,void* firer,void* bullet=nullptr);
void onDetonation(unsigned id,const void* coords);
bool sovietDeploy(void* unit,bool execute);
bool garrison(void* host,const char* id);
int epsilonArea(void* owner,const void* point,void* warhead,void* bomb,int& damage,void*& replacement);
bool epsilonWarheadImmune(void* victim,void* warhead);
bool blockDominance(void* victim);
void epsilonHealing(void* target,void* warhead,int amount);
void ivanBombBlastBegin(void* bomb,const void* coords,void* warhead);
void ivanBombBlastEnd(void* bomb);
int beginTruckBlast(unsigned frame,void* warhead,void* source,void* house,const void* point,int& damage,float baseSpread);
void endTruckBlast(unsigned frame);
int ivanDeathSpread(void* warhead,void* source,void* house);
void onDirectBlast(void* firer,const void* coords,void* warhead);
bool assaultTransport(void* carrier);
bool sovietPassengerTarget(void* carrier,void* target);
bool stopGravity(void* target,void* warhead);
bool concreteTower(void* object);
bool skipTowerDecay(void* animation);
void* siloAim(void* building);
int spyFormation(void* house,void* type,int count,void* aircraft);
bool ownFallout(void* projectile,const void* coords);
bool forgetFallout(const void* site);
void forgetProjectile(unsigned id);
void onCombat(void* victim,void* attacker);
void onDestroyed(void* victim,void* killer);
void onMainLoop();
// R06: production price hook (0x711F46). Applies query(house, category).priceBP.
int adjustProductionPrice(int price, void* house, void* type);
// R07: card panel draw (0x4F4583) and HUD mouse hook (0x777627).
bool playArrival(bool firstNotice);
void playPick(int tier);
void beforeTooltipDraw(void* data);
void drawPanel();
void paintIcon(int x,int y,int size,const char* key,int tint,bool clean=false);
void paintFace(int x,int y,int w,int h,const char* icon,const char* name,const char* text,int tier,int theme,bool selected,bool hover);
void paintPreferenceCard(int x,int y,int w,int h,int theme,int index,const char* name,
                         bool active,bool selected,bool hover);
void paintMiniFrame(int x,int y,int w,int h,int theme,int tier);
void paintCardDetail(int x,int y,int w,int h,const char* name,const char* text,int tier,int theme,int& page);
bool duplicateSalvo(void* unit,void* bullet);
bool panelMouse(void* window, unsigned msg, unsigned key, long coordinates);
int onCollectCrate(void* cell,void* collector);
}

