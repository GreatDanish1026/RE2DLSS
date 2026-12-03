-- RE2DLSS companion script (REFramework autorun).
-- Sets Resident Evil 2's Image Quality (render scale) to the DLSS mode chosen in the
-- RE2DLSS settings (REFramework menu, RE2DLSS section). The add-on writes the wanted scale (0 = leave the game's slider
-- alone) to reframework/data/RE2DLSS_mode.txt; this script applies it through
-- via.render.RenderConfig.ImageQualityRate, keeps it applied if the menu changes it, and puts the
-- game's own value back when the mode goes back to the slider or DLSS is switched off. It writes
-- the current value to reframework/data/RE2DLSS_status.txt for the overlay.

local rc_type = sdk.find_type_definition("via.render.RenderConfig")
local original = nil  -- the game's value before the first override
local frame = 0

local function get_rate(rc)
    return sdk.call_native_func(rc, rc_type, "get_ImageQualityRate")
end

local function set_rate(rc, v)
    sdk.call_native_func(rc, rc_type, "set_ImageQualityRate", v)
end

re.on_frame(function()
    frame = frame + 1
    if frame % 30 ~= 0 or not rc_type then return end
    local ok, err = pcall(function()
        local rc = sdk.get_native_singleton("via.render.RenderConfig")
        if not rc then return end
        local want = tonumber(fs.read("RE2DLSS_mode.txt") or "") or 0
        local cur = get_rate(rc)
        if want > 0 then
            if original == nil then original = cur end
            if math.abs(cur - want) > 0.001 then
                set_rate(rc, want)
                cur = get_rate(rc)
            end
        elseif original ~= nil then
            set_rate(rc, original)
            original = nil
            cur = get_rate(rc)
        end
        fs.write("RE2DLSS_status.txt", string.format("%.4f %d", cur or -1, frame))
    end)
    if not ok then fs.write("RE2DLSS_status.txt", "error " .. tostring(err)) end
end)

-- Full-resolution ray traced reflections (the add-on's "Full-resolution reflections" switch).
-- The add-on writes 0 (full resolution) or -1 (leave the game's setting) to
-- reframework/data/RE2DLSS_rt.txt; this sets via.render.ExperimentalRayTrace.SpecularResolution on
-- the main camera (0 = Origin_Res, 1 = Half_Res), keeps it there, and puts the game's value back
-- on -1. The current value goes to reframework/data/RE2DLSS_rt_status.txt.
local rt_typeof = nil
local rt_original = nil
local rt_frame = 0

local function rt_component()
    local cam = sdk.get_primary_camera()
    if not cam then return nil end
    local go = cam:call("get_GameObject")
    if not go then return nil end
    if not rt_typeof then rt_typeof = sdk.typeof("via.render.ExperimentalRayTrace") end
    if not rt_typeof then return nil end
    return go:call("getComponent(System.Type)", rt_typeof)
end

re.on_frame(function()
    rt_frame = rt_frame + 1
    if rt_frame % 30 ~= 15 then return end
    local ok, err = pcall(function()
        local want = tonumber(fs.read("RE2DLSS_rt.txt") or "") or -1
        if want < 0 and rt_original == nil then return end  -- nothing asked, nothing to undo
        local c = rt_component()
        if not c then return end
        local cur = c:call("get_SpecularResolution")
        if want >= 0 then
            if rt_original == nil then rt_original = cur end
            if cur ~= want then c:call("set_SpecularResolution", want) end
        else
            c:call("set_SpecularResolution", rt_original)
            rt_original = nil
        end
        fs.write("RE2DLSS_rt_status.txt", tostring(c:call("get_SpecularResolution")))
    end)
    if not ok then fs.write("RE2DLSS_rt_status.txt", "error " .. tostring(err)) end
end)

-- Lighting mode (the add-on's "Lighting" switch): game's raster lighting, the game's own ray traced
-- reflections, or pure path tracing. The add-on writes -1 (leave alone), 0 (raster), 1 (ray tracing)
-- or 2 (path tracing) to reframework/data/RE2DLSS_lighting.txt; this applies it on the main camera's
-- via.render.ExperimentalRayTrace the way REFramework's Graphics > Ray Tracing Tweaks does, and
-- puts the game's own values back on -1. Status goes to reframework/data/RE2DLSS_lighting_status.txt.
-- REFramework's own Ray Tracing Tweaks must be off (Graphics_RayTracingTweaks=false) or it fights this.
local lt_frame = 0
local lt_orig = nil        -- { mode =, enabled = } of the component before the first change
local lt_shadow_orig = nil -- DynamicShadowEnable before path tracing turned it off
local lt_enum = nil        -- { pure_pt = value, reflect = value or nil }
local lt_bounce, lt_spp = "?", "?"
local lt_addr = nil        -- the component the settings below were applied to
local lt_applied = nil     -- "<bounce>/<spp>" applied for path tracing, nil = apply again

local function lt_load_enum()
    if lt_enum then return lt_enum end
    local td = sdk.find_type_definition("via.render.ExperimentalRayTrace.Raytracing")
    if not td then return nil end
    local e = {}
    for _, f in ipairs(td:get_fields()) do
        if f:is_static() then
            local name = f:get_name():lower()
            local v = f:get_data(nil)
            if name:find("pure") and name:find("path") then e.pure_pt = v end
            -- RE2's own ray tracing runs as ASVGF (6); the enum has no "reflect" name in RE2
            -- (AmbientOcclusion, HybridPathTracing, PurePathTracing, PathSpaceFilter,
            -- ScreenSpacePhotonMapping, Debug, ASVGF).
            if name:find("reflect") and not e.reflect then e.reflect = v end
            if name == "asvgf" then e.asvgf = v end
        end
    end
    if e.pure_pt == nil then return nil end
    e.reflect = e.reflect or e.asvgf
    lt_enum = e
    return e
end

local function lt_call_if(obj, name, ...)
    local t = obj:get_type_definition()
    if t and t:get_method(name) then return true, obj:call(name, ...) end
    return false
end

local function lt_renderer_shadows(set)  -- static Renderer.DynamicShadowEnable
    local t = sdk.find_type_definition("via.render.Renderer")
    if not t then return nil end
    local g, s = t:get_method("get_DynamicShadowEnable"), t:get_method("set_DynamicShadowEnable")
    if not g or not s then return nil end
    if set ~= nil then s:call(nil, set) end
    return g:call(nil)
end

re.on_frame(function()
    lt_frame = lt_frame + 1
    if lt_frame % 30 ~= 7 then return end
    local ok, err = pcall(function()
        local lt_txt = fs.read("RE2DLSS_lighting.txt")
        if lt_txt == "" then return end  -- the plugin is rewriting the file: next tick
        local want = tonumber(lt_txt or "") or -1
        if want < 0 and lt_orig == nil then
            fs.write("RE2DLSS_lighting_status.txt", string.format("mode=-1 idle %d", lt_frame))
            return
        end
        local c = rt_component()
        if not c then return end
        local e = lt_load_enum()
        if not e then error("Raytracing enum / Pure Path Tracing not found") end
        local cur_mode = c:call("get_RaytracingMode")
        local _, cur_en = lt_call_if(c, "get_Enabled")
        if lt_orig == nil then lt_orig = { mode = cur_mode, enabled = cur_en } end
        -- Setters only run when something differs: calling them every 30 frames restarts the path
        -- tracer's accumulation (noisier, blurrier reflections) and stalls the raster frames.
        local addr = c:get_address()
        if addr ~= lt_addr then lt_addr, lt_applied = addr, nil end  -- new camera / component: re-apply

        if want == 2 then
            -- Bounces and samples per pixel: reframework/data/RE2DLSS_pt.txt "<bounce> <spp>", default
            -- 2 2. One bounce lacks reflections of lit surfaces (lights and Claire in glossy surfaces).
            local pt_txt = fs.read("RE2DLSS_pt.txt")
            if pt_txt == "" then return end  -- being rewritten: next tick
            local b, p = (pt_txt or ""):match("(%d+)%s+(%d+)")
            b, p = tonumber(b) or 2, tonumber(p) or 2
            if cur_en == false then lt_call_if(c, "set_Enabled", true) end
            if cur_mode ~= e.pure_pt then c:call("set_RaytracingMode", e.pure_pt); lt_applied = nil end
            local key = b .. "/" .. p
            if lt_applied ~= key then
                if not lt_call_if(c, "setBounce", b) then lt_call_if(c, "set_RayBounce", b) end
                lt_call_if(c, "setSpp", p)
                lt_bounce, lt_spp, lt_applied = b, p, key
            end
            local s = lt_renderer_shadows(nil)
            if s ~= nil then
                if lt_shadow_orig == nil then lt_shadow_orig = s end
                if s then lt_renderer_shadows(false) end
            end
        elseif want == 1 then
            local target = lt_orig.mode
            if target == e.pure_pt then target = e.reflect or 0 end  -- already path traced by something else
            if cur_en == false then lt_call_if(c, "set_Enabled", true) end
            if cur_mode ~= target then c:call("set_RaytracingMode", target) end
            lt_applied = nil
        elseif want == 0 then
            -- Put the game's own mode back and never touch Enabled: the game sets Enabled back every
            -- frame, and fighting it (re-disabling every 30 frames) cost about 40% of the frame rate.
            -- Whether the game ray traces then is its own Ray Tracing option (measured 2026-11-29:
            -- option off + mode 6 = plain raster, 167-196 fps in the main hall).
            local target = lt_orig.mode
            if target == e.pure_pt then target = e.reflect or 0 end
            if cur_mode ~= target then c:call("set_RaytracingMode", target) end
            lt_applied = nil
        end

        if want ~= 2 and lt_shadow_orig ~= nil then
            lt_renderer_shadows(lt_shadow_orig)
            lt_shadow_orig = nil
        end

        if want < 0 then  -- back to the game's own values, once
            if lt_orig.enabled ~= nil then lt_call_if(c, "set_Enabled", lt_orig.enabled) end
            c:call("set_RaytracingMode", lt_orig.mode)
            lt_orig = nil
        end

        local _, en = lt_call_if(c, "get_Enabled")
        local sh = lt_renderer_shadows(nil)
        fs.write("RE2DLSS_lighting_status.txt", string.format("mode=%d rt=%s spp=%s bounce=%s shadows=%s enabled=%s %d",
            want, tostring(c:call("get_RaytracingMode")), tostring(lt_spp), tostring(lt_bounce),
            tostring(sh), tostring(en), lt_frame))
    end)
    if not ok then fs.write("RE2DLSS_lighting_status.txt", "error " .. tostring(err)) end
end)
