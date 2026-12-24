app("Dots", 480, 420)
let dots = load([]), color = "#f2b41c", held = false

function draw() {
  clear("#12141a")
  if (mouseDown && mouseY > 60 && dots.length < 3000) {
    dots.push([mouseX, mouseY, color])
    held = true
  } else if (held && !mouseDown) {
    held = false
    save(dots)
  }
  for (const [x, y, c] of dots) circle(x, y, 5, c)
  const colors = ["#f2b41c", "#e5484d", "#30a46c", "#3b82f6"]
  colors.forEach((c, i) => {
    if (button(c === color ? "*" : " ", 16 + i * 46, 12, 38, 36, c)) color = c
  })
  if (button("Clear", 374, 12, 90, 36, "#3a3f4b")) { dots = []; save(dots) }
}
