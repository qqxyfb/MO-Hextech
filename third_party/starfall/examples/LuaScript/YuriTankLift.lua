local skill = {}
local fusePassive = "SFDemo_YuriTankLiftFuse"
local riseFrames = 85
local motionFrames = riseFrames * 2

function skill.onDeploy(ctx)
    local tanks = ctx:nearbyUnits(ctx.self, ctx.params.radius, {
        houses = "All",
        types = ctx.params.tanktypes,
    })

    for _, tank in ipairs(tanks) do
        if not tank:hasPassive(fusePassive) then
            -- 用同步随机数给每辆坦克选择不同的高度和漂移方向。
            local height = ctx:randomInt(15, 30) / 8
            local angle = ctx:randomInt(0, 359) * math.pi / 180
            local drift = ctx:randomInt(2, 6) / 8

            -- 位移曲线在总时长的一半达到最高点，水平漂移遇到障碍会停下。
            if ctx:action("ForceMove", {
                Target = tank,
                Offset = { x = drift * math.cos(angle), y = drift * math.sin(angle) },
                Height = height,
                Duration = motionFrames,
                Easing = "EaseOut",
                IgnoreCollision = false
            }) then
                ctx:action("GrantPassive", {
                    Target = tank,
                    Passive = fusePassive,
                    Duration = motionFrames,
                })
            end
        end
    end
end

function skill.startFuse(ctx)
    -- 先升至最高点，再独立等待 6–18 帧。尤里 X 离场后任务仍由坦克继续执行。
    ctx:schedule(riseFrames - ctx:randomInt(0, 25), "explode")
end

function skill.explode(ctx)
    if ctx.self:position() then
        ctx:action("SelfDestruct")
    end
end

return skill
