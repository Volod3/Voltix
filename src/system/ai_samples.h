// GameOS — робочі зразки за жанром: до прохання «зроби змійку» додається така сама вже перевірена гра, і навіть слабка модель відштовхується від неї.
#pragma once
struct AiSample { const char* words; const char* code; };      // слова (частини слів) через пробіл, малими літерами
static const AiSample AI_SAMPLES[] = {
{"snake змій змія", R"(--[[ GameOS app
name = Snake
]]
local S, GW, GH = 5, 24, 10
local body, dx, dy, nx, ny, food, t, score, over
local function free(x, y) for _, c in ipairs(body) do if c.x == x and c.y == y then return false end end return true end
local function feed() repeat food = {x = math.random(0, GW - 1), y = math.random(0, GH - 1)} until free(food.x, food.y) end
local function reset() body = {{x = 12, y = 5}, {x = 11, y = 5}, {x = 10, y = 5}} dx, dy, nx, ny, t, score, over = 1, 0, 1, 0, 0, 0, false feed() end
function init() reset() end
function update(dt)
  if pressed("b") then exit() end
  if over then if pressed("a") then reset() end return end
  if pressed("left") and dx == 0 then nx, ny = -1, 0 end
  if pressed("right") and dx == 0 then nx, ny = 1, 0 end
  if pressed("up") and dy == 0 then nx, ny = 0, -1 end
  if pressed("down") and dy == 0 then nx, ny = 0, 1 end
  t = t + dt
  if t < math.max(0.07, 0.17 - score * 0.004) then return end
  t = 0 dx, dy = nx, ny
  local h = {x = (body[1].x + dx) % GW, y = (body[1].y + dy) % GH}
  if not free(h.x, h.y) then over = true shake(4) tone(150, 300) return end
  table.insert(body, 1, h)
  if h.x == food.x and h.y == food.y then score = score + 1 tone(900, 40) burst(4 + h.x * S + 2, 13 + h.y * S + 2, 8) feed() else table.remove(body) end
end
function draw()
  header("Score " .. score)
  frame(2, 12, GW * S + 4, GH * S + 2)
  for i, c in ipairs(body) do box(4 + c.x * S, 13 + c.y * S, S - 1, S - 1, i == 1 and 1 or 0) end
  circle(4 + food.x * S + 2, 13 + food.y * S + 2, 1.5 + math.sin(millis() / 120) * 0.5, true)
  if over then color(0) box(24, 24, 80, 26) color(1) frame(24, 24, 80, 26, 3) center(28, "Game over") font("small") center(41, "A: again") end
end)"},
{"space shoot shmup invader galaga alien ship plane tank стріл косм корабл літак прибул інопланет танк", R"(--[[ GameOS app
name = Shooter
]]
local y, shots, foes, stars, wait, cool, score, lives, over
local function reset() y, shots, foes, wait, cool, score, lives, over = 36, {}, {}, 0.5, 0, 0, 3, false end
function init() stars = {} for i = 1, 24 do stars[i] = {x = math.random(0, 127), y = math.random(13, 63), v = math.random(8, 45)} end reset() end
function update(dt)
  if pressed("b") then exit() end
  for _, s in ipairs(stars) do s.x = s.x - s.v * dt if s.x < 0 then s.x = 127 s.y = math.random(13, 63) end end
  if over then if pressed("a") then reset() end return end
  if key("up") then y = math.max(16, y - 70 * dt) end
  if key("down") then y = math.min(60, y + 70 * dt) end
  cool = cool - dt
  if key("a") and cool <= 0 then cool = 0.22 table.insert(shots, {x = 14, y = y}) tone(1400, 15) end
  for i = #shots, 1, -1 do shots[i].x = shots[i].x + 160 * dt if shots[i].x > 130 then table.remove(shots, i) end end
  wait = wait - dt
  if wait <= 0 then wait = math.max(0.35, 1.1 - score * 0.02) table.insert(foes, {x = 132, y = math.random(18, 58), v = 28 + score, p = math.random() * 6}) end
  for i = #foes, 1, -1 do
    local f = foes[i] f.x = f.x - f.v * dt f.p = f.p + 3 * dt
    local fy, dead = f.y + math.sin(f.p) * 4, false
    for k = #shots, 1, -1 do if math.abs(shots[k].x - f.x) < 7 and math.abs(shots[k].y - fy) < 5 then table.remove(shots, k) dead = true break end end
    if dead then score = score + 1 burst(f.x, fy, 14) tone(300, 40) table.remove(foes, i)
    elseif f.x < 12 then table.remove(foes, i) lives = lives - 1 shake(4) tone(140, 150) if lives <= 0 then over = true end end
  end
end
function draw()
  for _, s in ipairs(stars) do pixel(s.x, s.y) end
  for _, s in ipairs(shots) do box(s.x, s.y, 5, 1) end
  for _, f in ipairs(foes) do sprite(f.x - 5, f.y + math.sin(f.p) * 4 - 3, "..#....#..|...####...|..##..##..|.########.|.#.####.#.|...#..#...") end
  if not over then sprite(3, y - 3, "##........|.###......|..#######.|.#########|..#######.|.###......|##........") end
  header("Score " .. score .. "  HP " .. lives)
  if over then center(26, "Game over") font("small") center(40, "A: again  B: exit") end
end)"},
{"arkanoid breakout brick pong ball paddle аркан цегл кульк м'яч мяч ракетк понг", R"(--[[ GameOS app
name = Bricks
]]
local px, bx, by, vx, vy, bricks, stuck, score, lives, over
local function level() bricks = {} for r = 0, 3 do for c = 0, 9 do table.insert(bricks, {x = 4 + c * 12, y = 14 + r * 5}) end end end
local function serve() stuck, vx, vy = true, 38, -48 end
local function reset() px, score, lives, over = 52, 0, 3, false level() serve() end
function init() reset() end
function update(dt)
  if pressed("b") then exit() end
  if over then if pressed("a") then reset() end return end
  if key("left") then px = math.max(0, px - 110 * dt) end
  if key("right") then px = math.min(W - 24, px + 110 * dt) end
  if stuck then bx, by = px + 12, 56 if pressed("a") or pressed("up") then stuck = false tone(700, 30) end return end
  bx, by = bx + vx * dt, by + vy * dt
  if bx < 2 then bx, vx = 2, math.abs(vx) end
  if bx > 125 then bx, vx = 125, -math.abs(vx) end
  if by < 14 then by, vy = 14, math.abs(vy) end
  if vy > 0 and by > 56 and by < 62 and bx > px - 2 and bx < px + 26 then vy = -math.abs(vy) * 1.02 vx = (bx - px - 12) * 5 tone(500, 15) end
  if by > 66 then lives = lives - 1 shake(4) tone(140, 200) if lives <= 0 then over = true else serve() end end
  for i = #bricks, 1, -1 do
    local b = bricks[i]
    if bx > b.x - 2 and bx < b.x + 13 and by > b.y - 2 and by < b.y + 6 then
      table.remove(bricks, i) vy = -vy score = score + 1 burst(b.x + 5, b.y + 2, 8) tone(900, 20) break
    end
  end
  if #bricks == 0 then level() serve() toast("Level up!") end
end
function draw()
  header("Score " .. score .. "  HP " .. lives)
  for _, b in ipairs(bricks) do box(b.x, b.y, 11, 4) end
  box(px, 60, 24, 3, 1)
  circle(bx, by, 2, true)
  if over then center(38, "Game over") font("small") center(50, "A: again") end
end)"},
{"flappy bird jump over dino птах пташ птиц флап динозав", R"(--[[ GameOS app
name = Flappy
]]
local y, v, pipes, t, score, over, started
local function reset() y, v, pipes, t, score, over, started = 34, 0, {}, 0, 0, false, false end
function init() reset() end
function update(dt)
  if pressed("b") then exit() end
  if over then if pressed("a") then reset() end return end
  if pressed("a") or pressed("up") then started = true v = -72 tone(600, 15) end
  if not started then y = 34 + math.sin(millis() / 200) * 2 return end
  v = v + 210 * dt y = y + v * dt t = t - dt
  if t <= 0 then t = 1.5 table.insert(pipes, {x = 130, gap = math.random(24, 48)}) end
  for i = #pipes, 1, -1 do
    local p = pipes[i] p.x = p.x - 45 * dt
    if not p.done and p.x < 14 then p.done = true score = score + 1 tone(1000, 30) pop(24, y - 8, "+1") end
    if p.x < 32 and p.x + 12 > 20 and (y - 4 < p.gap - 12 or y + 4 > p.gap + 12) then over = true end
    if p.x < -14 then table.remove(pipes, i) end
  end
  if y > 60 or y < 14 then over = true end
  if over then burst(26, y, 24) shake(5) tone(140, 250) end
end
function draw()
  for _, p in ipairs(pipes) do box(p.x, 12, 12, p.gap - 24) box(p.x - 1, p.gap - 15, 14, 3) box(p.x - 1, p.gap + 12, 14, 3) box(p.x, p.gap + 15, 12, 64 - p.gap - 15) end
  if not over then sprite(20, y - 4, v < 0 and "....####..|..##...##.|##.#..#.##|#####...##|.###...##.|..######.." or "....####..|..##...##.|.#.#..#.##|.#......##|.######.#.|..######..") end
  line(0, 63, 127, 63)
  header("Score " .. score)
  if not started then font("small") center(52, "A: flap") end
  if over then color(0) box(24, 22, 80, 28) color(1) frame(24, 22, 80, 28, 3) center(26, "Game over") font("small") center(40, "A: again") end
end)"},
{"platform mario jump runner hero coin платформ маріо стриб біг герой монет", R"(--[[ GameOS app
name = Jumper
]]
local x, y, vx, vy, ground, cam, coins, score, last
local plats = {{0, 56, 90}, {104, 48, 30}, {146, 40, 30}, {188, 50, 40}, {240, 42, 26}, {278, 34, 26}, {316, 46, 40}, {368, 56, 80}}
local function reset() x, y, vx, vy, ground, cam, score, last = 10, 40, 0, 0, false, 0, 0, 1 coins = {} for i, p in ipairs(plats) do if i > 1 then table.insert(coins, {x = p[1] + p[3] / 2, y = p[2] - 9}) end end end
function init() reset() end
function update(dt)
  if pressed("b") then exit() end
  local want = 0
  if key("left") then want = -62 last = -1 end
  if key("right") then want = 62 last = 1 end
  vx = vx + (want - vx) * math.min(1, 10 * dt)
  if ground and (pressed("a") or pressed("up")) then vy = -128 ground = false tone(500, 25) end
  vy = vy + 300 * dt
  local old = y
  x = clamp(x + vx * dt, 0, 440) y = y + vy * dt ground = false
  for _, p in ipairs(plats) do if vy >= 0 and x + 7 > p[1] and x + 1 < p[1] + p[3] and old + 9 <= p[2] + 1 and y + 9 >= p[2] then y = p[2] - 9 vy = 0 ground = true end end
  for i = #coins, 1, -1 do local c = coins[i] if math.abs(c.x - x - 4) < 7 and math.abs(c.y - y - 4) < 8 then table.remove(coins, i) score = score + 1 tone(1100, 40) pop(c.x - cam, c.y - 6, "+1") end end
  if y > 80 then shake(5) tone(140, 200) reset() end
  if #coins == 0 then toast("You win!") tone(1300, 200) reset() end
  cam = lerp(cam, clamp(x - 55, 0, 320), math.min(1, 6 * dt))
end
function draw()
  for i = 0, 8 do circle(i * 40 - (cam * 0.3) % 40, 70, 18) end
  color(0) box(0, 58, 128, 6) color(1)
  for _, p in ipairs(plats) do box(p[1] - cam, p[2], p[3], 3) for k = 4, p[3] - 3, 6 do pixel(p[1] - cam + k, p[2] + 5) end end
  for _, c in ipairs(coins) do circle(c.x - cam, c.y + math.sin(millis() / 200 + c.x), 2 + math.sin(millis() / 150)) end
  local step = ground and math.abs(vx) > 8 and math.floor(millis() / 90) % 2 == 0
  sprite(x - cam, y, step and "..####..|..#.##..|..####..|.######.|#.####.#|..####..|.##..##.|##....##|........" or "..####..|..#.##..|..####..|.######.|#.####.#|..####..|..#..#..|..#..#..|..##.##.")
  header("Coins " .. score .. "/" .. (#plats - 1))
end)"},
{"2048 puzzle match memory grid board chess tic голово пазл пам'ят памят шах хрестик плитк сапер", R"(--[[ GameOS app
name = 2048
]]
local g, score, over
local function add() local e = {} for i = 1, 16 do if g[i] == 0 then e[#e + 1] = i end end if #e > 0 then g[e[math.random(#e)]] = math.random() < 0.9 and 2 or 4 end end
local function reset() g, score, over = {}, 0, false for i = 1, 16 do g[i] = 0 end add() add() end
local function slide(first, step, stride)
  local moved = false
  for l = 0, 3 do
    local at, vals = first + l * stride, {}
    for k = 0, 3 do local v = g[at + k * step] if v > 0 then vals[#vals + 1] = v end end
    local i = 1
    while i < #vals do if vals[i] == vals[i + 1] then vals[i] = vals[i] * 2 score = score + vals[i] table.remove(vals, i + 1) end i = i + 1 end
    for k = 0, 3 do local v = vals[k + 1] or 0 if g[at + k * step] ~= v then moved = true g[at + k * step] = v end end
  end
  return moved
end
local function stuck() for i = 1, 16 do if g[i] == 0 or (i % 4 > 0 and g[i] == g[i + 1]) or (i < 13 and g[i] == g[i + 4]) then return false end end return true end
function init() reset() end
function update(dt)
  if pressed("b") then exit() end
  if over then if pressed("a") then reset() end return end
  local m = false
  if pressed("left") then m = slide(1, 1, 4) elseif pressed("right") then m = slide(4, -1, 4)
  elseif pressed("up") then m = slide(1, 4, 1) elseif pressed("down") then m = slide(13, -4, 1) end
  if m then add() tone(500 + math.min(900, score), 20) over = stuck() if over then shake(4) tone(150, 300) end end
end
function draw()
  font("small")
  for i = 0, 15 do
    local x, y, v = 2 + (i % 4) * 21, (i // 4) * 16, g[i + 1]
    if v >= 64 then box(x, y, 20, 15, 2) color(0) else frame(x, y, 20, 15, 2) end
    if v > 0 then local s = tostring(v) text(x + 10 - width(s) / 2, y + 5, s) end
    color(1)
  end
  text(92, 6, "SCORE") text(92, 15, score) text(92, 44, over and "A: again" or "arrows") text(92, 54, "B: exit")
  if over then font("normal") text(90, 28, "Over!") end
end)"},
{"timer clock counter pomodoro stopwatch tool list note habit таймер годинник лічильник секундомір помодоро список трекер нагад", R"(--[[ GameOS app
name = Focus
]]
local mins, left, run, done, flash = 25, 25 * 60, false, 0, 0
function init() done = tonumber(load_data() or "0") or 0 end
function update(dt)
  if pressed("b") then exit() end
  if not run then
    if repeated("up") then mins = math.min(90, mins + 1) left = mins * 60 tone(900, 10) end
    if repeated("down") then mins = math.max(1, mins - 1) left = mins * 60 tone(700, 10) end
    if pressed("left") or pressed("right") then mins = mins == 25 and 5 or 25 left = mins * 60 tone(800, 15) end
  end
  if pressed("a") then run = not run tone(run and 1000 or 500, 40) end
  if run then
    left = left - dt
    if left <= 0 then run = false done = done + 1 save(tostring(done)) left = mins * 60 flash = 3 play("d:d=8,o=6,b=140:c,e,g,4c7") toast("Time is up!") end
  end
  flash = math.max(0, flash - dt)
end
function draw()
  header("Focus")
  local s = math.ceil(left)
  font("big") center(20, string.format("%02d:%02d", s // 60, s % 60))
  bar(8, 42, 112, 5, 1 - left / (mins * 60))
  font("small") text(3, 56, run and "A: pause" or "A: start") local d = "done " .. done text(124 - width(d), 56, d)
  if flash > 0 and math.floor(flash * 6) % 2 == 0 then frame(0, 0, 128, 64, 4) end
end)"},
{"quiz question test trivia word вікторин питан запитан тест слов", R"(--[[ GameOS app
name = Quiz
]]
local list = {
  {"Biggest planet?", "Mars", "Jupiter", "Earth", 2}, {"2 to the power 10?", "1024", "512", "2048", 1},
  {"Fastest animal?", "Horse", "Lion", "Cheetah", 3}, {"Bits in a byte?", "4", "16", "8", 3},
}
local n, pick, score, state, wait = 1, 1, 0, "ask", 0
function update(dt)
  if pressed("b") then exit() end
  if state == "end" then if pressed("a") then n, pick, score, state = 1, 1, 0, "ask" end return end
  if state == "show" then wait = wait - dt if wait <= 0 then n = n + 1 pick = 1 state = n > #list and "end" or "ask" end return end
  if repeated("up") then pick = (pick - 2) % 3 + 1 tone(700, 10) end
  if repeated("down") then pick = pick % 3 + 1 tone(700, 10) end
  if pressed("a") then
    state, wait = "show", 1
    if pick == list[n][5] then score = score + 1 tone(1200, 120) burst(110, 20 + pick * 12, 16) else tone(160, 250) shake(4) end
  end
end
function draw()
  if state == "end" then header("Result") font("big") center(20, score .. " / " .. #list) font("small") center(50, "A: again  B: exit") return end
  local q = list[n]
  header(n .. "/" .. #list .. "  score " .. score)
  font("small") text(3, 15, q[1])
  font("normal")
  for i = 1, 3 do
    local y = 14 + i * 12
    if i == pick then box(2, y - 1, 124, 12, 2) color(0) end
    text(8, y, q[i + 1]) color(1)
    if state == "show" and i == q[5] then font("small") if i == pick then color(0) end text(100, y + 2, "yes!") color(1) font("normal") end
  end
end)"},
};
