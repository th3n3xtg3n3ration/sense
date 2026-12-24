app("Animal Quiz", 400, 400)
const questions = shuffle([
  { ask: "Which animal is the largest?", right: "Blue whale", wrong: ["Elephant", "Giraffe"] },
  { ask: "How many legs has a spider?", right: "Eight", wrong: ["Six", "Ten"] },
  { ask: "Which bird cannot fly?", right: "Ostrich", wrong: ["Swan", "Eagle"] }
])
for (const q of questions) q.answers = shuffle([q.right, ...q.wrong])
let at = 0, points = 0, chosen = null

function draw() {
  clear("#12141a")
  if (at === questions.length) {
    title("You have " + points + " of " + questions.length)
    if (buttons(["Play again"], 200)) { at = 0; points = 0 }
    return
  }
  const q = questions[at]
  title(q.ask)
  text("Question " + (at + 1) + " of " + questions.length, 200, 60, 14, "#9aa0ac", "center")
  q.answers.forEach((answer, i) => {  // one below the other
    const color = !chosen ? "#262a33" : answer === q.right ? "#30a46c" : answer === chosen ? "#e5484d" : "#262a33"
    if (button(answer, 40, 110 + i * 60, 320, 48, color) && !chosen) {
      chosen = answer
      if (answer === q.right) points++
    }
  })
  if (chosen && buttons(["Next"], 320)) { at++; chosen = null }
}
