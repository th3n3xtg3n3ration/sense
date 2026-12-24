app("Animal Quiz", 400, 400)
const questions = [
  { ask: "Which animal is the largest?", answers: ["Blue whale", "Elephant", "Giraffe"], right: 0 },
  { ask: "How many legs has a spider?", answers: ["Six", "Eight", "Ten"], right: 1 },
  { ask: "Which bird cannot fly?", answers: ["Swan", "Eagle", "Ostrich"], right: 2 }
]
let at = 0, points = 0, chosen = -1

function draw() {
  clear("#12141a")
  if (at === questions.length) {
    text("You have " + points + " of " + questions.length, 200, 120, 24, "white", "center")
    if (button("Play again", 130, 200, 140, 44, "#3b82f6")) { at = 0; points = 0 }
    return
  }
  const q = questions[at]
  text("Question " + (at + 1) + " of " + questions.length, 200, 24, 14, "#9aa0ac", "center")
  text(q.ask, 200, 54, 24, "white", "center")
  q.answers.forEach((answer, i) => {  // one below the other
    const y = 110 + i * 60
    const color = chosen < 0 ? "#262a33" : i === q.right ? "#30a46c" : i === chosen ? "#e5484d" : "#262a33"
    if (button(answer, 40, y, 320, 48, color) && chosen < 0) {
      chosen = i
      if (i === q.right) points++
    }
  })
  if (chosen >= 0 && button("Next", 130, 320, 140, 44, "#3b82f6")) { at++; chosen = -1 }
}
