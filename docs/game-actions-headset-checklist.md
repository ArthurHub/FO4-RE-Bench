# Judging the game actions in the headset

For [the prototype](game-actions-design.md#the-prototype). About 15 minutes, for two: one wears the headset, the other sends the command (`do=...` of the bench's devbench action
`actions`) and says when. Stand outside on level ground with a loaded gun, in a save that may be thrown away. Start with `do=list`: nothing is blocked.

| | The other sends | You do | What should happen |
| --- | --- | --- | --- |
| 1 | `do=block action=Jump` | Press your jump button some times, then walk and shoot | No jump. Everything else works as always |
| 2 | `do=do action=Jump`, three times | Nothing, then once while walking | You jump each time as by the button. Then `do=allow action=Jump`: the button works again |
| 3 | `do=block action=Sneak`, `do=do action=Sneak` twice | Press your sneak button | The button does nothing. The command has you crouch, then stand |
| 4 | `do=hold action=Attack`, after two seconds `do=release action=Attack` | Hold an automatic gun away from people | It fires until the release and stops at once. No round comes after it |
| 5 | `do=block action=Attack` | Pull the trigger at a wall, then point at a door and activate it, then open the Pip-Boy and pick something with the trigger | No shot. The door and the Pip-Boy work |
| 6 | `do=allow action=Attack`, `do=block action=Reload`, `do=do action=Reload` | Fire some rounds, press your reload button | The button does nothing. The command reloads, with the hands as always |
| 7 | `do=block action=Pipboy`, `do=do action=Pipboy page=3`, the same again | Try to open the Pip-Boy your way | It stays shut. The command opens it on the map, and then closes it |
| 8 | `do=block action=Pause`, `do=do action=Pause`, `do=menu event=Cancel` | Press the menu button, then hold it in a settlement | No pause menu, but the workshop still opens. The command opens the pause menu, `Cancel` closes it, and your wands work after |
| 9 | `do=block action=Vats`, `do=do action=Vats` | Look at an enemy or a settler, press the VATS button | The button does nothing. The command opens VATS, and choosing and shooting in it works |
| 10 | `do=hold action=Turn x=0.5`, `do=release action=Turn` | Nothing | The room turns smoothly to the right and stops. Say whether it is comfortable |

At the end `do=allow` for each action in `do=list` that still has a `blockedBy`.

For each step: as it should, or what was different. What matters most: a press that is lost or stuck afterwards (a gun that goes on firing, a stick that does nothing), and hands or menus that behave
in another way than after the button.
