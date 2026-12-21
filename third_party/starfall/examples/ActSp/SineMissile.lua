local flight = {}
local amplitude = 0.7
local lift = 0.45
local transitionFrames = 8

function flight.onLaunch(p)
    local state = p.state
    state.center = p:position()
    state.speed = math.max(1, p:weaponSpeed()) / 256

    -- 每发只在发射时抽签。相位和周期随弹体状态保存。
    state.period = p:randomInt(24, 32)
    state.phase = p:randomInt(0, state.period - 1)
end

function flight.onTick(p)
    local state = p.state
    local center = state.center
    local target = p:targetPoint()
    local dx = target.x - center.x
    local dy = target.y - center.y
    local dz = target.z - center.z
    local horizontal = math.sqrt(dx * dx + dy * dy)
    local distance = math.sqrt(horizontal * horizontal + dz * dz)

    if distance <= state.speed then
        p:moveTo(target.x, target.y, target.z)
        return
    end

    -- 中心沿瞄准方向前进。左右振幅和抬升在发射及命中前逐渐收拢。
    local step = state.speed / distance
    center.x = center.x + dx * step
    center.y = center.y + dy * step
    center.z = center.z + dz * step
    local fade = math.min(1, p.age / transitionFrames, (distance / state.speed - 1) / transitionFrames)
    local angle = 2 * math.pi * (p.age + state.phase) / state.period
    local offset = horizontal > 0 and amplitude * fade * math.sin(angle) / horizontal or 0
    p:moveTo(center.x - dy * offset, center.y + dx * offset, center.z + lift * fade)
end

return flight
