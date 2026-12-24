app("Split the bill", 360, 440)

let tip = 10, people = 2

function draw() {
  text("Split the bill", 24, 20, 24)
  text("The bill", 24, 72, 14, "gray")
  const bill = Number(input("bill", 24, 94, 312, 40, "0.00").replace(",", ".")) || 0
  text("Tip", 24, 150, 14, "gray")
  const tips = [0, 5, 10, 15, 20]
  tips.forEach((t, i) => {
    if (button(t + "%", 24 + i * 63, 172, 58, 36, t === tip ? "#8e4ec6" : undefined)) tip = t
  })
  text("People", 24, 226, 14, "gray")
  if (button("-", 24, 248, 58, 36)) people = Math.max(1, people - 1)
  text(people, 180, 252, 24, undefined, "center")
  if (button("+", 278, 248, 58, 36)) people++
  rect(24, 310, 312, 104, "#8e4ec6", 14)
  text("Each pays", 44, 326, 14, "#ffffffbb")
  text((bill * (1 + tip / 100) / people).toFixed(2), 44, 350, 40, "white")
}
