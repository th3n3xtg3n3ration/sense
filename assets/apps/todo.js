app("To do", 380, 520)

let items = load([])

function add() {
  const what = input("new", 20, 60, 260, 38, "").trim()
  if (!what) return
  items.unshift({ what, done: false })
  setInput("new", "")
  save(items)
}

function key(k) {
  if (k === "Enter") add()
}

function draw() {
  const open = items.filter(i => !i.done).length
  text(open === 0 ? "All done" : open + " to do", 20, 16, 24)
  input("new", 20, 60, 260, 38, "What is next?")
  if (button("Add", 290, 60, 70, 38, "#12a594")) add()
  items.slice(0, 9).forEach((item, i) => {
    const y = 116 + i * 42
    rect(20, y, 340, 36, "#8b8d9822", 8)
    if (button(item.done ? "✓" : " ", 26, y + 6, 24, 24, item.done ? "#12a594" : undefined)) {
      item.done = !item.done
      save(items)
    }
    text(item.what, 60, y + 9, 14, item.done ? "gray" : undefined)
    if (item.done) line(60, y + 19, 60 + textWidth(item.what, 14), y + 19, "gray", 1)
    if (button("×", 330, y + 6, 24, 24)) {
      items = items.filter(other => other !== item)
      save(items)
    }
  })
}
