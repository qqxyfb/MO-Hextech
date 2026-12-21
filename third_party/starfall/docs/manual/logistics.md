# Logistics

Ground vehicles, Jumpjet vehicles and building-assigned infantry collect goods for a home building. A truck picks the nearest reachable supplier among its house's supply buildings and public terrain sources. It uses its native `Dock=` list at buildings and loads from adjacent cells at terrain sources. When the delivery berth is occupied, laden trucks approach separate waiting cells near the station and claim a freed berth immediately. Each trip carries one item type, with one independent cargo slot per item.

Jumpjet vehicles use the same cargo settings and can cross gaps between ground movement zones. With `BalloonHover=no` they land to work. With `BalloonHover=yes` they work from a stationary hover. A berth inside a building foundation is reserved through the native dock link while the vehicle uses a clear adjacent cell.

| Section | Setting | Meaning |
| --- | --- | --- |
| `[Starfall.LogisticsItems]` | `0=Parts` | Register an item by ID. |
| Vehicle | `Logistics.Capacity` | Cargo slots, default 0. Passenger capacity is independent. |
| Vehicle | `Dock` | Native list of compatible station types. Include both ends of the route. |
| Vehicle | `Logistics.HarvestAnim` | Terrain collection graphic at the nose. Defaults to the native eight-direction `OREGATH` image. A registered SHP animation ID selects a custom graphic. Use `None` to disable. |
| Vehicle | `Logistics.HarvestAnim.FLH` | Forward, left and height offsets relative to the hull, in leptons. Defaults to `128,0,0`. |
| Porter, vehicle or building | `PipScale=Cargo` | Show cargo on selection. Buildings combine the capacities of all items into one row. Each on-hand item type contributes a colored segment, followed by empty slots. Capacities above 16 are scaled to 16 pips. |
| Building | `NumberOfDocks` | Native berth count. Each berth needs an accessible docking position. |
| Building | `Logistics.Storage.<ID>` | Capacity for this item, default 0. |
| Building | `Logistics.Initial.<ID>` | Starting stock, default 0, capped at capacity. |
| Building | `Logistics.Supply` | Comma-separated list of items available to other stations. |
| Building | `Logistics.RequestBelow.<ID>` | Start replenishment when stock plus incoming orders falls below this level. Default 0. |
| Building | `Logistics.RequestTo.<ID>` | Target level per replenishment order. Defaults to capacity. |

```ini
[Starfall.LogisticsItems]
0=Parts
1=Tools

[GAPILL]
PipScale=Cargo
NumberOfDocks=1
Logistics.Storage.Parts=12
Logistics.Initial.Parts=12
Logistics.Supply=Parts

[NALASR]
PipScale=Cargo
NumberOfDocks=1
Logistics.Storage.Tools=4
Logistics.Initial.Tools=2
Logistics.Storage.Parts=6
Logistics.RequestBelow.Parts=3
Logistics.RequestTo.Parts=6

[HTK]
Dock=GAPILL,NALASR
Logistics.Capacity=4
PipScale=Cargo
```

With two trucks the order for six splits into four and two. Dispatch reserves stock, loading debits the supplier, and arrival credits the requester. Hover over an owned building to see stock and incoming quantities, or over a truck to see its current job. Stock, outstanding orders and loaded cargo persist across saves.

The selected sentry gun shows ten cargo pips. It starts with two tools. After delivery, its row shows six parts, two tools and two empty slots.

### Infantry porters

A requester releases its own ground infantry beside the building. Porters collect from cells beside friendly supply buildings or terrain, then deliver and wait beside their home. Only infantry released by the building join its roster.

| Section | Setting | Meaning |
| --- | --- | --- |
| Building | `Logistics.WorkerType` | Ground infantry type to release. Omit to disable. |
| Building | `Logistics.WorkerCount` | Number per building, default 1 when a worker type is configured. |
| Building | `Logistics.WorkerRespawnDelay` | Frames to wait after a loss is detected, default 300. A blocked exit waits for space. |
| Infantry | `Logistics.Capacity` | Items per trip, default 1 for porters. |

```ini
[NALASR]
Logistics.WorkerType=SLAV
Logistics.WorkerCount=2
Logistics.Storage.Timber=4
Logistics.RequestBelow.Timber=1

[SLAV]
Logistics.Capacity=2
PipScale=Cargo
```

On capture, workers still owned by the previous owner transfer with the building. When the home is removed, survivors are released from freight duty.

Porters face the terrain source and loop their infantry art's `Shovel` sequence while gathering. Porters without this sequence collect at the same rate.

### Terrain suppliers

Terrain objects provide finite stock shared by all houses. A truck reserves stock, loads from a reachable cell beside the terrain, and delivers to its home dock. Each instance starts with its own inventory. Both trucks and porters turn to face the terrain before starting the harvest timer or collecting an instant load.

| Terrain type setting | Meaning |
| --- | --- |
| `Logistics.Supply` | Comma-separated list of registered item IDs. |
| `Logistics.Initial.<ID>` | Initial quantity of each item per instance, default 0. |
| `Logistics.FramesPerItem` | Simulation frames per item for each porter or truck, from 0 to 1000000. The default of 0 loads the reserved lot on arrival. |
| `Logistics.DepletedTerrain` | Terrain type to place at the same anchor after the last item is collected. Omit to remove the exhausted object. |

```ini
[Starfall.LogisticsItems]
0=Timber

[TREE01]
Logistics.Supply=Timber
Logistics.Initial.Timber=6
Logistics.FramesPerItem=30
Logistics.DepletedTerrain=TREE03
```

With this setting each truck loads its first item after 30 frames at the collection spot and the next after another 30. Saves preserve cargo and the remaining frames for the next item. If the replacement footprint is obstructed, the exhausted source waits for space and retries.

### Cargo conditions and actions

`Self.Cargo.<ItemID>` and `Target.Cargo.<ItemID>` read live stock from the holder and event counterpart or current target. Buildings report their inventory. Carriers report pieces already aboard, including a partial harvest. Reservations are excluded. An existing unit with no matching stock returns zero. An absent target has no value.

`GenerateCargo` and `ConsumeCargo` take a registered `Action.Item`, a positive `Action.Amount` (integer or formula, default 1) and a unit `Action.Target` (default `Self`). Each batch succeeds in full or leaves cargo unchanged. Failure stops the remaining ordinary ordered actions. A depot accepts items with configured storage. Trucks and bound porters carry one item type per trip.

```ini
[SpendTimber]
Trigger=OnInterval
Interval=90
Condition.Formula=$(Self.Cargo.Timber >= 2)
Action=ConsumeCargo
Action.Item=Timber
Action.Amount=2
```
