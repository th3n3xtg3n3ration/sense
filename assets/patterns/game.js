app("Catch", 400, 460)
let x = 170, points = 0, best = load(0), over = false, apple = { x: 200, y: 60 }, fall = 140

function draw() {
  clear("#12141a")
  if (over) {
    text("Game over", 200, 130, 40, "white", "center")
    text(points + " points, the best is " + best, 200, 190, 14, "#9aa0ac", "center")
    if (button("Play again", 130, 240, 140, 44, "#3b82f6")) { over = false; points = 0; fall = 140; apple.y = 60 }
    return
  }
  if (down("ArrowLeft")) x = Math.max(0, x - 320 * dt)
  if (down("ArrowRight")) x = Math.min(320, x + 320 * dt)
  apple.y += fall * dt
  if (apple.y > 415 && apple.y < 440 && apple.x > x - 10 && apple.x < x + 90) {
    points++
    fall += 12
    apple = { x: random(20, 380), y: 60 }
  } else if (apple.y > 470) {
    over = true
    best = Math.max(best, points)
    save(best)
  }
  text("Points: " + points, 200, 16, 24, "white", "center")
  circle(apple.x, apple.y, 12, "#e5484d")
  rect(x, 425, 80, 14, "#3b82f6", 7)
}
