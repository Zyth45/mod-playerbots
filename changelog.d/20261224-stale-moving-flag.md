### Bots stuck in place walk again
A random bot could keep the mark of a walk that had ended: it then waited for that walk for good, and neither travelled nor cast. The mark is dropped after a minute without a move (`AiPlayerbot.CoaLive.StrandedMinutes`, 0 turns it off).
