app("Lucky Card", 340, 300)
let card = random(1, 10), message = "Higher or lower?", points = load(0)

function guess(higher) {
  const next = random(1, 10)
  const right = higher ? next >= card : next <= card
  points = right ? points + 1 : 0
  message = right ? "Right!" : "Wrong, start again"
  card = next
  save(points)
}

function draw() {
  clear("#12141a")
  title(message)
  box(card, 115, 70, 110, 110, "#262a33", "white", 40)
  text("Points: " + points, 170, 194, 14, "#9aa0ac", "center")
  const pressed = buttons(["Lower", "Higher"], 230)
  if (pressed) guess(pressed === "Higher")
}
