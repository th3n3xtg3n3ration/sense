app("Bricks", 480, 560)

const colors = ["#e93d82", "#f76b15", "#f5d90a", "#30a46c", "#3b82f6"]
let bricks, ball, paddle, score, lives, best = load(0), playing = false

function start() {
  bricks = []
  for (let r = 0; r < 5; r++)
    for (let c = 0; c < 8; c++) bricks.push({ x: 12 + c * 57, y: 56 + r * 26, r })
  score = 0, lives = 3, paddle = 200
  serve()
}

function serve() {
  ball = { x: 240, y: 380, vx: random(-2.5, 2.5), vy: 5 }
}

function step() {
  if (down("ArrowLeft")) paddle -= 8
  else if (down("ArrowRight")) paddle += 8
  else if (mouseDown) paddle = mouseX - 45
  paddle = Math.max(0, Math.min(390, paddle))
  ball.x += ball.vx
  ball.y += ball.vy
  if (ball.x < 8 || ball.x > 472) ball.vx = -ball.vx
  if (ball.y < 48) ball.vy = Math.abs(ball.vy)
  if (ball.vy > 0 && ball.y > 508 && ball.y < 524 && ball.x > paddle - 6 && ball.x < paddle + 96) {
    ball.vy = -Math.abs(ball.vy)
    ball.vx = (ball.x - paddle - 45) / 9
  }
  const hit = bricks.findIndex(b => ball.x > b.x - 6 && ball.x < b.x + 58 && ball.y > b.y - 6 && ball.y < b.y + 26)
  if (hit >= 0) {
    bricks.splice(hit, 1)
    ball.vy = -ball.vy
    score += 10
  }
  if (ball.y > 570) {
    lives--
    if (lives > 0) serve()
  }
  if (lives === 0 || bricks.length === 0) {
    playing = false
    if (score > best) save(best = score)
  }
}

function draw() {
  if (playing) step()
  clear("#12141a")
  text("Score " + score, 14, 14, 14, "white")
  text("Best " + best, 466, 14, 14, "gray", "right")
  for (let i = 0; i < lives; i++) circle(226 + i * 16, 22, 5, "#e93d82")
  for (const b of bricks) rect(b.x, b.y, 52, 20, colors[b.r], 5)
  rect(paddle, 514, 90, 12, "white", 6)
  circle(ball.x, ball.y, 7, "white")
  if (!playing) {
    text(bricks.length === 0 ? "You won!" : lives === 0 ? "Game over" : "Bricks", 240, 270, 28, "white", "center")
    if (button("Play", 180, 320, 120, 42, "#3b82f6")) {
      start()
      playing = true
    }
  }
}

function key(k) {
  if (k === " " && !playing) {
    start()
    playing = true
  }
}

start()
