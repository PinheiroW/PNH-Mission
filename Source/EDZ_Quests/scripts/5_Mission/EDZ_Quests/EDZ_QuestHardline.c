// EDZ_Quests - optional link to DayZ Expansion Hardline reputation (quest fields HardlineReputation and
// RequiredHardlineReputation). The calls into Hardline are compiled only when that mod is loaded: it sets the define
// EXPANSIONMODHARDLINE itself. Without it every answer here is "not there", nothing of Expansion is referenced, and
// EDZ_Quests starts and runs exactly as it does on a server that has never seen Expansion.
class EDZ_QHardline
{
	// Hardline's scripts are on this server
	static bool Loaded()
	{
#ifdef EXPANSIONMODHARDLINE
		return true;
#else
		return false;
#endif
	}

	// Hardline is loaded and its reputation is switched on (UseReputation in Hardline's own HardlineSettings.json)
	static bool Active()
	{
#ifdef EXPANSIONMODHARDLINE
		ExpansionHardlineSettings hs = GetExpansionSettings().GetHardline(false);
		if (hs)
			return hs.UseReputation;
		return false;
#else
		return false;
#endif
	}

	// the player's reputation as Hardline holds it; 0 when there is none to read
	static int Get(PlayerBase player)
	{
#ifdef EXPANSIONMODHARDLINE
		if (player)
			return player.Expansion_GetReputation();
#endif
		return 0;
	}

	// adds (or with a minus number takes away) reputation. Hardline keeps it inside its own limits and saves it.
	// Server only. Returns the reputation afterwards.
	static int Add(PlayerBase player, int amount)
	{
#ifdef EXPANSIONMODHARDLINE
		if (player)
		{
			player.Expansion_AddReputation(amount);
			return player.Expansion_GetReputation();
		}
#endif
		return 0;
	}
}
