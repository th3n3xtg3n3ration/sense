app("Shopping", 380, 460)
let things = load([])

function add(name) {
  if (!name.trim() || things.length === 8) return
  things.push({ name: name.trim(), done: false })
  setInput("new", "")
  save(things)
}

function key(k) { if (k === "Enter") add(input("new", 20, 60, 250, 40)) }

function draw() {
  clear("#12141a")
  text("Shopping", 20, 18, 24, "white")
  const name = input("new", 20, 60, 250, 40, "What do you need?")
  if (button("Add", 280, 60, 80, 40, "#3b82f6")) add(name)
  things.forEach((t, i) => {
    const y = 116 + i * 40
    if (button(t.done ? "x" : " ", 20, y, 30, 30, t.done ? "#30a46c" : "#262a33")) { t.done = !t.done; save(things) }
    text(t.name, 62, y + 5, 14, t.done ? "#6b7280" : "white")
    if (button("Delete", 290, y, 70, 30, "#3a3f4b")) { things.splice(i, 1); save(things) }
  })
}
