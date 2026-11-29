class CfgPatches
{
	class EDZ_Quests
	{
		units[] = {"EDZ_QuestNPC", "EDZ_QuestNPC_Boris", "EDZ_QuestNPC_Cyril", "EDZ_QuestNPC_Denis", "EDZ_QuestNPC_Elias", "EDZ_QuestNPC_Francis", "EDZ_QuestNPC_Guo", "EDZ_QuestNPC_Hassan", "EDZ_QuestNPC_Indar", "EDZ_QuestNPC_Jose", "EDZ_QuestNPC_Kaito", "EDZ_QuestNPC_Lewis", "EDZ_QuestNPC_Manua", "EDZ_QuestNPC_Niki", "EDZ_QuestNPC_Oliver", "EDZ_QuestNPC_Peter", "EDZ_QuestNPC_Quinn", "EDZ_QuestNPC_Rolf", "EDZ_QuestNPC_Seth", "EDZ_QuestNPC_Taiki", "EDZ_QuestNPC_Baty", "EDZ_QuestNPC_Eva", "EDZ_QuestNPC_Frida", "EDZ_QuestNPC_Gabi", "EDZ_QuestNPC_Helga", "EDZ_QuestNPC_Irena", "EDZ_QuestNPC_Judy", "EDZ_QuestNPC_Keiko", "EDZ_QuestNPC_Linda", "EDZ_QuestNPC_Lina", "EDZ_QuestNPC_Maria", "EDZ_QuestNPC_Naomi"};
		weapons[] = {};
		requiredVersion = 0.1;
		requiredAddons[] = {"DZ_Data", "DZ_Scripts", "DZ_Characters"};
	};
};

class CfgMods
{
	class EDZ_Quests
	{
		dir = "EDZ_Quests";
		inputs = "EDZ_Quests/data/Inputs.xml";
		picture = "";
		action = "";
		hideName = 1;
		hidePicture = 1;
		name = "EDZ Quests";
		credits = "EDZ";
		author = "EDZ";
		authorID = "0";
		version = "0.1";
		extra = 0;
		type = "mod";
		dependencies[] = {"Game", "World", "Mission"};
		class defs
		{
			class gameScriptModule
			{
				value = "";
				files[] = {"EDZ_Quests/scripts/3_Game"};
			};
			class worldScriptModule
			{
				value = "";
				files[] = {"EDZ_Quests/scripts/4_World"};
			};
			class missionScriptModule
			{
				value = "";
				files[] = {"EDZ_Quests/scripts/5_Mission"};
			};
		};
	};
};

// NPC bodies: plain survivor models. Clothing comes from NPCs.json at runtime, so one body class per face is enough.
class CfgVehicles
{
	class HouseNoDestruct;
	// the quest board: the mod's own poster board (data\questboard.p3d, built by tools\make_questboard_p3d.ps1): posts and
	// plank in vanilla wood, the 2:1 "poster" face takes the texture below (2048x1024; a flat colour also works:
	// "#(argb,8,8,3)color(0.55,0.08,0.08,1,co)")
	class EDZ_QuestBoard: HouseNoDestruct
	{
		scope = 2;
		displayName = "Quest Board";
		model = "\EDZ_Quests\data\questboard.p3d";
		forceFarBubble = "true";
		hiddenSelections[] = {"poster"};
		hiddenSelectionsTextures[] = {"EDZ_Quests\data\questboard_poster_co.paa"};
	};
	class SurvivorM_Mirek;
	class SurvivorM_Boris;
	class SurvivorM_Cyril;
	class SurvivorM_Denis;
	class SurvivorM_Elias;
	class SurvivorM_Francis;
	class SurvivorM_Guo;
	class SurvivorM_Hassan;
	class SurvivorM_Indar;
	class SurvivorM_Jose;
	class SurvivorM_Kaito;
	class SurvivorM_Lewis;
	class SurvivorM_Manua;
	class SurvivorM_Niki;
	class SurvivorM_Oliver;
	class SurvivorM_Peter;
	class SurvivorM_Quinn;
	class SurvivorM_Rolf;
	class SurvivorM_Seth;
	class SurvivorM_Taiki;
	class SurvivorF_Baty;
	class SurvivorF_Eva;
	class SurvivorF_Frida;
	class SurvivorF_Gabi;
	class SurvivorF_Helga;
	class SurvivorF_Irena;
	class SurvivorF_Judy;
	class SurvivorF_Keiko;
	class SurvivorF_Linda;
	class SurvivorF_Lina;
	class SurvivorF_Maria;
	class SurvivorF_Naomi;

	// scope 1: spawnable by script but NOT a playable body. DayZGame() puts every scope-2 class that IsKindOf SurvivorBase into the
	// new-character pool, so scope 2 here made fresh players spawn as this NPC (no inventory, no actions). Never raise it to 2.
	class EDZ_QuestNPC: SurvivorM_Mirek { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Boris: SurvivorM_Boris { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Cyril: SurvivorM_Cyril { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Denis: SurvivorM_Denis { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Elias: SurvivorM_Elias { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Francis: SurvivorM_Francis { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Guo: SurvivorM_Guo { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Hassan: SurvivorM_Hassan { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Indar: SurvivorM_Indar { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Jose: SurvivorM_Jose { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Kaito: SurvivorM_Kaito { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Lewis: SurvivorM_Lewis { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Manua: SurvivorM_Manua { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Niki: SurvivorM_Niki { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Oliver: SurvivorM_Oliver { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Peter: SurvivorM_Peter { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Quinn: SurvivorM_Quinn { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Rolf: SurvivorM_Rolf { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Seth: SurvivorM_Seth { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Taiki: SurvivorM_Taiki { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Baty: SurvivorF_Baty { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Eva: SurvivorF_Eva { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Frida: SurvivorF_Frida { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Gabi: SurvivorF_Gabi { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Helga: SurvivorF_Helga { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Irena: SurvivorF_Irena { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Judy: SurvivorF_Judy { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Keiko: SurvivorF_Keiko { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Linda: SurvivorF_Linda { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Lina: SurvivorF_Lina { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Maria: SurvivorF_Maria { scope = 1; displayName = "Quest Giver"; };
	class EDZ_QuestNPC_Naomi: SurvivorF_Naomi { scope = 1; displayName = "Quest Giver"; };
};
