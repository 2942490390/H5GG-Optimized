-- H5GG gglua 兼容层示例（与 Android GameGuardian 脚本语法一致）
-- 可直接在 H5GG 中通过 h5gg.doLuaFile(path) 加载

-- H5GG 版本要求（GG 脚本常见写法）
if gg.VERSION_INT and gg.VERSION_INT < 79000 then
  gg.alert("需要更高版本的 H5GG")
  return
end

-- 1. 基础搜索（与 gg.searchNumber 参数一致）
gg.searchNumber("100", gg.TYPE_DWORD)
local count = gg.getResultCount()
gg.toast("搜索结果: " .. count)

-- 2. 读取前 10 个结果并打印
local results = gg.getResults(10)
for i, r in ipairs(results) do
  print(string.format("地址=0x%X 值=%s", r.address, tostring(r.value)))
end

-- 3. 批量读取（比逐个 getValue 快很多）
local values = gg.getValues({
  {address = 0x10284EF88, type = gg.TYPE_DWORD},
  {address = 0x10284EF8C, type = gg.TYPE_FLOAT},
})
for i, v in ipairs(values) do
  print("批量读取:", tostring(v.value))
end

-- 4. 批量写入
gg.setValues({
  {address = 0x10284EF88, type = gg.TYPE_DWORD, value = 99999},
})

-- 5. 改善搜索（二次搜索）
gg.searchNumber("99999", gg.TYPE_DWORD)

-- 6. hookLua：挂钩游戏脚本中的全局 Lua 函数
gg.hookLua("onPlayerHurt", function(damage)
  print("onPlayerHurt 被调用, 原始伤害:", tostring(damage))
  -- 调用原始实现
  local ret = gg.callOriginal("onPlayerHurt", damage)
  -- 修改返回值（锁血示例）
  return 1
end)

-- 7. 定时锁值（配合 setValues）
local t = 0
local timer = setInterval or function(fn, ms) return nil end
-- 在 H5GG 的 JS 侧可用 setInterval；Lua 侧可用 gg.sleep 循环
for i = 1, 5 do
  gg.sleep(500)
  gg.editAll("99999", gg.TYPE_DWORD)
end

-- 8. 解除 hook
gg.unhookLua("onPlayerHurt")
gg.clearResults()
gg.alert("gglua 演示完成")
