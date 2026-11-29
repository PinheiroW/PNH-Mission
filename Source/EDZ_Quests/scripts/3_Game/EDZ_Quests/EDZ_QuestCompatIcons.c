// EDZ_Quests - our shields registered as DayZ Expansion map icons under their texture names, so a marker can simply
// SetIcon(EDZ_QIcons.Objective(o)). Compiled only when Expansion Core is loaded (its define); lives in 3_Game because
// a modded class must sit in the module of the class it extends.

#ifdef EXPANSIONMODCORE
modded class ExpansionIcons
{
	override void Generate()
	{
		super.Generate();
		TStringArray names = {"mk_quest_available", "mk_quest_turnin", "mk_quest_active", "mk_obj_travel", "mk_obj_kill", "mk_obj_collect", "mk_obj_deliver", "mk_obj_talk", "mk_obj_drive", "mk_obj_craft", "mk_obj_action", "mk_npc_map", "mk_done", "mk_failed", "mk_tracked", "hud_marker"};
		foreach (string n : names)
		{
			AddIcon(n, EDZ_QConst.TEX + n + ".paa");
			// the same names with a _pack suffix point at an icon pack PBO named EDZ_QuestIcons (see iconpack/README-ICONS.md);
			// markers use them when the server has Settings.IconPath set. Unused (and harmless) without such a pack.
			AddIcon(n + "_pack", "EDZ_QuestIcons/gui/textures/" + n + ".paa");
		}
	}
}
#endif
