app("Lamp", 360, 400)
let seconds = 0, speed = 1

function draw() {
  seconds += dt * speed
  const wave = Math.sin(seconds)  // goes slowly from -1 to 1 and back again
  clear("#12141a")
  text(Math.cos(seconds) > 0 ? "It gets brighter" : "It gets darker", 180, 24, 24, "white", "center")
  circle(180, 190, 80 + wave * 40, "#8e4ec6")
  circle(180 + wave * 120, 310, 6, "#9aa0ac")
  if (button("Slower", 30, 330, 140, 44, "#3a3f4b")) speed = Math.max(0.5, speed - 0.5)
  if (button("Faster", 190, 330, 140, 44, "#3b82f6")) speed = Math.min(4, speed + 0.5)
}
