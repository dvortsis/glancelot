# Changed files, damaged icons, and what travels with exported settings

**Decided by:** the lead, January 1, 2027. They belong to SHOWN-FILE-IDENTITY (PR 162), ICO-FOLLOWUP (PR 169) and FILE-SAFETY-02 part b (PR 170).

- **A photo that another program saved by replacing the file counts as another file** until its new picture has been seen. From the outside, an edited photo and a different one with the same name look alike. Until then a command for the old one is refused, and the message asks the person to check.
- **Comparing photos uses the same rule.** It is in one place, `src/core/same_file.hpp`, so that two parts of the app never disagree about the same file.
- **A damaged header inside an icon refuses the whole icon,** also when it belongs to one of the smaller pictures. The size in such a header means nothing, so that picture could be the largest, and the icon would open blurred without a word.
- **Layouts travel with exported settings, and the settings for displays don't.** A layout is how a person likes to arrange the window. Display settings name the displays of one computer.
- **An import takes layouts over for each window number and leaves the other layouts alone.** Saved presets are joined by name, and a name that is taken gets a number. So an import adds presets and removes none.
- **A new folder, and the target of a copy or a move, is refused at 260 characters or more,** with a message that names the cause. This is the rule that already holds for other commands that change files.
