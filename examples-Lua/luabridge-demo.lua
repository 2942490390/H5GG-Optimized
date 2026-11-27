-- ============================================================
-- H5GG 宿主 Lua 桥接器示例 (gg.hostLua*)
--
-- 与 gglua 内嵌引擎不同，本模块复用宿主游戏自己的 Lua 环境：
--   定位 lua_State → 解析 lua_* C API → 在游戏 Lua 中 loadstring + pcall。
--
-- 重点：所有函数对畸形传参都返回「错误结果」而不是抛错中断脚本。
--   * 执行类函数：成功返回 nil，失败返回错误字符串
--   * 查询类函数：非法参数返回 nil / false
--   * 可使用 pcall 包裹进一步兜底
-- ============================================================

-- 安全的执行封装：检查第二个返回值（错误信息）
local function safeExec(label, ...)
  local r, err = pcall(function(...) return gg.hostLuaExec(...) end, ...)
  if not r then
    print(label .. " [pcall异常] " .. tostring(err))
    return false
  end
  if err then
    print(label .. " ✗ " .. tostring(err))
    return false
  end
  print(label .. " ✓")
  return true
end

-- -------- 1. 初始化 --------
-- 不传参数时使用默认 profile "sky-7.9"；传非法类型也不会抛错
local ok = gg.hostLuaInit("sky-7.9")
print("hostLuaInit:", ok)
print("dlsym found:", gg.hostLuaDlsym())

-- -------- 2. 定位 lua_State --------
local n = gg.hostLuaScan(16)   -- 上限 4096
print("候选 lua_State 数:", n)

-- 手动设置：可传数字或 "0x..." 字符串；非法地址返回 false + 错误信息
local okSet, errSet = gg.hostLuaSetState(0x105A3C00)
if not okSet then print("setState 失败:", tostring(errSet)) end

-- 异常传参防护测试（旧版 luaL_checkstring 会抛错中断脚本，现在安全返回）
local r1, e1 = gg.hostLuaSetState("bad")     -- 非法地址字符串
print("setState('bad') =>", r1, tostring(e1))
local r2, e2 = gg.hostLuaExec()              -- 缺少参数
print("exec() =>", r2, tostring(e2))
local r3, e3 = gg.hostLuaStartEvent(nil)     -- nil 事件名
print("startEvent(nil) =>", r3, tostring(e3))

-- -------- 3. 校验主状态 --------
if gg.hostLuaValidate() then
  print("已确认游戏主 lua_State")

  -- -------- 4. 执行脚本 --------
  safeExec("exec(print)", "print('in game lua!')")
  safeExec("exec(语法错误)", "this is not valid +++")

  -- -------- 5. 调用全局函数 / 读全局 --------
  local callErr = gg.hostLuaCall("__no_such_fn__", 1, "abc", true)
  if callErr then print("call 错误:", callErr) end

  local v = gg.hostLuaGetGlobal("someValue")
  print("getGlobal(someValue):", tostring(v))
  print("getGlobal(nil):", tostring(gg.hostLuaGetGlobal(nil)))

  -- -------- 6. 事件 helper --------
  local hok, herr = gg.hostLuaInstallHelpers()
  if not hok then print("installHelpers 失败:", herr) end
  local sok, serr = gg.hostLuaStartEvent("AvatarChargeEnergy")
  if not sok then print("startEvent 失败:", serr) end
else
  print("未确认主状态，跳过执行类操作")
end

-- -------- 7. 状态总览 --------
local st = gg.hostLuaStatus()
for k, v in pairs(st) do print("  " .. k .. " = " .. tostring(v)) end

print("luabridge-demo 结束 —— 所有异常传参均被安全处理。")
