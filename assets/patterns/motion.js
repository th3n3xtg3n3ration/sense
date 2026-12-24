app("Swing", 360, 400)
let speed = 1, angle = 0

function draw() {
  angle += dt * speed
  const swing = Math.sin(angle * 2), x = 180 + swing * 110, y = 250 - swing * swing * 40
  clear("#12141a")
  text(swing > 0 ? "To the right" : "To the left", 180, 24, 24, "white", "center")
  line(180, 80, x, y, "#9aa0ac", 3)
  circle(180, 80, 6, "#9aa0ac")
  circle(x, y, 30 + swing * 6, "#8e4ec6")
  if (button("Slower", 30, 330, 140, 44, "#3a3f4b")) speed = Math.max(0.5, speed - 0.5)
  if (button("Faster", 190, 330, 140, 44, "#3b82f6")) speed = Math.min(4, speed + 0.5)
}
