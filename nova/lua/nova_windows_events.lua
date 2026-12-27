local function func(key,env)
    require("nova_windows_userdict").activate(env)
    require("nova_windows_acronyms").prepare(key,env.engine.context)
    if key.keycode~=0xffffff or key:release() then return 2 end
    env.engine.context:refresh_non_confirmed_composition()
    return 1
end
local function init(env)
    require("nova_windows_userdict").attach(env)
    require("nova_windows_acronyms").migrate()
    require("nova_windows_memory").migrate()
    env.commit=env.engine.context.commit_notifier:connect(function(ctx)
        local store=require("nova_windows_userdict")
        store.activate(env)
        if store.private(ctx) then return end
        local learned,error=pcall(require("nova_windows_memory").record,ctx)
        if not learned then log.error("nova_windows_memory: "..tostring(error)) end
        local ok,err=pcall(require("nova_windows_acronyms").record,ctx)
        if not ok then log.error("nova_windows_acronyms: "..tostring(err)) end
    end)
end
local function fini(env)
    require("nova_windows_userdict").detach(env)
    if env.commit then env.commit:disconnect() end
end
return {init=init,func=func,fini=fini}
