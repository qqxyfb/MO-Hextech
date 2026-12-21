# Miscellaneous

[Manual home](../manual.md)

## Custom ground pickups

Register each type in `[Starfall.PickupTypes]`. Its section accepts `Image` (optional theater unit-palette SHP, transparent index 0, one animation frame per four game frames), `Lifetime` (positive game frames, default `-1` for permanent), and one of `Action`, `Actions`, or `RandomActions` with the usual action parameters. The default art is used when the custom image is omitted or unavailable. Native crate limits and expiration are independent. Pickups skip native crate overlays. Targeted native crates whose final cell contains a pickup search within three cells for a legal alternative, failing if none exists. Random crate refreshes skip occupied cells through the normal retry path.

To clear all remaining wave tokens, use `Action=RemovePickup`, `Action.Range=-1`, and `Action.PickupTypes=SF_WaveToken`. Range uses the actual landing cell. Unknown IDs invalidate the action. Lua accepts the same fields, for example `ctx:action("RemovePickup", {Target=ctx.point, Range=5, PickupTypes={"SF_MedKit","SF_SupplyBox"}})`. It returns true if at least one pickup was removed.

Ground infantry and vehicles collect pickups once. On SpawnPickup, Action.Owner defaults to None for public access. Self, Attacker, Victim, Neutral and Player1 through Player8 assign an owner at spawn time. Action.AllowAllies defaults to yes for the owner and its current allies. Set it to no for owner-only collection. Public items remain open to every player. Other units pass through. Ownership persists in saved games. Self and Target resolve to the collector, VictimLocation to the pickup cell. If several units occupy the same cell, the eligible unit with the lowest object ID wins. A full-health collector still consumes a healing pickup. Ground pickups persist in saves.

`PickupSound.Audience` accepts Self (collector), Allies (collector and allies) or All. If omitted, it inherits the soundmd.ini Audience (default All).

`PickupAnim` (animation ID) and `PickupSound` (sound ID or `wav:path`) each default to empty. Each plays once at the pickup cell when a unit collects the item. Expiration and `RemovePickup` skip both.

```ini
[Starfall.PickupTypes]
0=SF_MedKit

[SF_MedKit]
Image=sfmedkit.shp
Lifetime=900
Actions=SF_KitHeal,SF_KitMoney

[SF_KitHeal]
Action=Heal
Action.Target=Self
Action.Amount=50

[SF_KitMoney]
Action=GiveCredits
Action.Amount=200

[Starfall.PassiveTypes]
100=SF_DropKit

[SF_DropKit]
Trigger=OnKill
Filter.TargetHouse=Enemies
Action=SpawnPickup
Action.Target=VictimLocation
Action.PickupType=SF_MedKit
```

`Action.CrateType` accepts `Random,Money,Unit,HealBase,Cloak,Explosion,Napalm,Squad,Darkness,Reveal,Armor,Speed,Firepower,ICBM,Invulnerability,Veteran,IonStorm,Gas,Tiberium,Pod`. `Random` uses the current native `[Powerups]` weights.

## Superweapon launch messages

Native and ActionSequence superweapon sections accept separate launch messages. Set only `Starfall.Message` for an owner-only notice. Each omitted relation stays silent. Observers receive none.

```ini
[IronCurtainSpecial]
Starfall.Message=Iron Curtain activated.
Starfall.Message.Allies=An ally has activated the Iron Curtain.
Starfall.Message.Enemies=An enemy has activated the Iron Curtain.
```

Each field accepts literal text or `csf:LABEL`. The native message list uses the launching player's color and the standard message delay. Allies excludes the launcher.

## ActionSequence superweapons

`Type=ActionSequence` is provided by Starfall and can run without Ares/Phobos. Each native registered superweapon entry retains its own sidebar identity and recharge. Native buildings grant it through `SuperWeapon` or `SuperWeapon2`.

```ini
[SuperWeaponID]
Type=(ActionSequence)
; ActionSequence.

Starfall.Actions=(list)
; Required nonempty ordered action-section list; duplicate steps remain steps.

Starfall.Target=(Point)
; Point only; default point behavior.

SW.RequiresHouse=(none, owner, allies, team, enemies, others, all)
; Restricts the owner of an object in the selected cell. Default none (unrestricted).
SW.RequiresTarget=(none, land, water, empty, infantry, units, buildings, all)
; Restricts the selected cell's terrain and contents. Default none (unrestricted).
SW.AffectsHouse=(none, owner, allies, team, enemies, others, all)
; Eligible recipients of unit-targeted results. Default all. None excludes every house.
SW.AffectsTarget=(none, land, water, empty, infantry, units, buildings, all)
; Eligible terrain and object classes for unit-targeted results. Default all. None imposes no restriction.

RechargeTime=(number)
; Native game minutes, not Starfall frames.

```

Direct INI steps support positional actions targeting `Point` (or omitted target), money/research-point actions targeting `Owner` (or omitted target), and `RunScript` with no explicit target. SpawnUnit and SpawnBuilding owner may use `Owner`/`Self`, `Neutral`, or player-slot aliases. To heal, damage, or move particular units from Lua, first obtain live handles and pass them explicitly.

These four filters use Ares-compatible values and work with Starfall alone. Combine values with commas. Terrain and contents must each match if specified. `units` covers vehicles and aircraft, `team` covers the owner and allies, and `others` covers allies and enemies. Empty cells have no house to check. Invalid targeting preserves the charge. Unit results recheck the recipient when they execute, including scheduled Lua callbacks. Queries can still see other units. A warhead detonated at a point uses its own area damage rules.

**Native rules fragment**, assuming the referenced native names exist:

```ini
[SuperWeaponTypes]
SF01=FieldSupply

[GAPILE]
SuperWeapon=FieldSupply

[FieldSupply]
Type=ActionSequence
UIName=Name:MTNK
SidebarImage=GTNKICON
RechargeTime=1
IsPowered=no
Starfall.Actions=SF_DropTank,SF_SupplyCredits

[SF_DropTank]
Action=SpawnUnit
Action.Target=Point
Action.UnitType=MTNK
Action.Owner=Owner

[SF_SupplyCredits]
Action=GiveCredits
Action.Target=Owner
Action.Amount=500
```

Sequence Lua receives `ctx.point`, `ctx.owner`, `ctx.superWeapon`, and `ctx.castId`; initial self/target are nil. Timers and state are associated with the cast, not an imaginary caster unit. Cast state is retired when no pending tasks remain; persistent animations follow their own ownership/lifetime rules.
