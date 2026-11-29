// EDZ_Quests - shared data model, constants and JSON helpers (3_Game: visible to world and mission scripts on both sides).
// Sister mod of EDZ_Racing: same NPC, RPC, JSON and menu plumbing, applied to quests and achievements.

class EDZ_QConst
{
	static const string VERSION = "0.9.0";
	static const string DIR = "$profile:EDZ_Quests";
	static const string FILE_SETTINGS = "$profile:EDZ_Quests/Settings.json";
	static const string FILE_QUESTS = "$profile:EDZ_Quests/Quests.json";
	static const string FILE_NPCS = "$profile:EDZ_Quests/NPCs.json";
	static const string FILE_ACHIEVEMENTS = "$profile:EDZ_Quests/Achievements.json";
	static const string DIR_PLAYERS = "$profile:EDZ_Quests/Players";
	static const string DIR_OBJECTSETS = "$profile:EDZ_Quests/ObjectSets";   // DayZ Editor JSON exports or Expansion .map files, by name
	static const string DIR_QUESTS = "$profile:EDZ_Quests/Quests";      // one quest per file, loaded after Quests.json (same ID = the file wins)
	static const string DIR_BACKUP = "$profile:EDZ_Quests/Backup";      // config files as they were before a mod update rewrote them (AutoUpdateFiles)

	// one RPC id for the whole mod; the first int in the payload is the sub-command (EDZ_Racing uses 84302751)
	static const int RPC_ID = 84302752;

	static const int C2S_OPEN = 1;         // "" = nearest NPC, "journal" = no NPC (hotkey)
	static const int C2S_ACCEPT = 2;       // quest id
	static const int C2S_TURNIN = 3;       // quest id, or "<quest id>|<i>,<j>" with the picked RewardChoices positions (0.9.0)
	static const int C2S_ABANDON = 4;      // quest id
	static const int C2S_TRACK = 5;        // quest id, "" = untrack
	static const int C2S_CLAIM = 6;        // "" collect pending rewards; "<n>|<i>,<j>" = the picks for the pending choice n, then collect (0.9.0)
	static const int C2S_CLOSE = 8;        // "" the menu was closed (a walking NPC may resume)
	static const int C2S_ADMIN = 7;        // "list" | "reload" | "reset <uid> <quest|all>" | "give <uid> <quest>" | "complete <uid> <quest>" | "stats <uid>"
	static const int C2S_CARD = 21;        // quest id: send the full card (description, dialogue, objectives, reward items)
	static const int C2S_ACH = 22;         // "" send the achievement list (Achievements tab)
	static const int S2C_MENU = 10;        // EDZ_QMenuData json
	static const int S2C_STATE = 11;       // EDZ_QStateData json (HUD tracker + markers)
	static const int S2C_MESSAGE = 12;     // status line for the menu
	static const int S2C_VOICE = 13;       // "<soundset>|<npc id>" played on the NPC client side
	static const int S2C_CHUNK = 15;       // "<sub>|<index>|<count>|<part>"
	static const int S2C_CARD = 16;        // EDZ_QQuestInfo json, Full = 1
	static const int S2C_ACH = 17;         // EDZ_QAchList json
	static const int CHUNK_SIZE = 700;

	static const int MENU_ID = 7733922;
	static const string INPUT_JOURNAL = "UAEDZQuestsJournal";
	static const string INPUT_HUD = "UAEDZQuestsHud";          // cycles the HUD: full, marker only, hidden
	static const string TEX = "EDZ_Quests/gui/textures/";

	// objective types
	static const string OBJ_TRAVEL = "travel";
	static const string OBJ_COLLECT = "collect";
	static const string OBJ_DELIVER = "deliver";
	static const string OBJ_KILL = "kill";
	static const string OBJ_ACTION = "action";
	static const string OBJ_CRAFT = "craft";
	static const string OBJ_TALK = "talk";
	static const string OBJ_DRIVE = "drive";
	static const string OBJ_STAT = "stat";
	static const string OBJ_SPAWN = "spawn";      // the server spawns Count of Classes at Position; killing them completes it
	static const string OBJ_STASH = "stash";      // a container the server places for the player (buried stash, crate, chest) with Loot inside

	// quest states as sent to the client
	static const string ST_AVAILABLE = "available";
	static const string ST_ACTIVE = "active";
	static const string ST_COMPLETE = "complete";   // all objectives done, waiting for the turn-in
	static const string ST_DONE = "done";           // completed before and not (yet) repeatable
	static const string ST_LOCKED = "locked";       // prerequisites missing

	// stat keys tracked for every player (achievements and "stat" objectives read these)
	static const string STAT_KILLS_INFECTED = "kills_infected";
	static const string STAT_KILLS_ANIMAL = "kills_animal";
	static const string STAT_KILLS_PLAYER = "kills_player";
	static const string STAT_KILLS_AI = "kills_ai";
	static const string STAT_KILLS_TOTAL = "kills_total";
	static const string STAT_DEATHS = "deaths";
	static const string STAT_DISTANCE = "distance_m";
	static const string STAT_PLAYTIME = "playtime_s";
	static const string STAT_QUESTS = "quests_completed";
	static const string STAT_CRAFTS = "crafts";
	static const string STAT_ACTIONS = "actions";
	static const string STAT_FISH = "fish_caught";
	static const string STAT_VEHICLES = "vehicles_driven";
	static const string STAT_ACHIEVEMENTS = "achievements";
	static const string STAT_XP = "experience";          // quest experience (EnableLevels); tiers are computed from it
}

// ---------------- configuration files ----------------

// one tier: Settings.Levels[0] is tier 1, [1] tier 2... tier 0 is where everyone starts
class EDZ_QLevelDef
{
	string Name;                       // shown as "Tier 2 - Scavenger"; empty = the number alone
	int XP;                            // total experience needed to reach this tier
	ref array<ref EDZ_QItem> Rewards;  // handed over on reaching it (same shape as quest Rewards), optional

	void EDZ_QLevelDef()
	{
		Rewards = new array<ref EDZ_QItem>;
	}
}

class EDZ_QSettings
{
	int ConfigVersion = 1;
	bool AutoUpdateFiles = true;           // a mod update that adds fields rewrites the owner's config files in the new layout (backup first); false = never
	float TickSeconds = 1.0;               // engine update interval (travel checks, time limits, playtime)
	int InventoryCheckSeconds = 2;         // how often collect objectives count the player's inventory
	int DistanceSampleSeconds = 5;         // distance stat sampling; teleports and respawns are ignored
	int StatSaveSeconds = 120;             // how often changed player files are flushed to disk (also on disconnect and every quest event)
	float NpcTalkDistance = 6.0;
	int MaxActiveQuests = 10;
	bool RewardsToInventory = true;        // true = rewards go straight into the inventory when the player is on foot; otherwise they wait at any NPC
	bool AnnounceAchievementsToAll = true;
	bool AnnounceQuestsToAll = false;
	bool ShowHudTracker = true;
	bool ShowHudMarker = true;             // chevron over the tracked objective
	bool ShowMapMarkers = true;            // vanilla map marks for active objectives (compat add-ons feed LBmaster / Expansion maps)
	bool EnableVoice = true;               // play the sound sets named in Quests.json / NPCs.json on the NPC
	float VoiceDistance = 30.0;            // players within this of the NPC hear it
	bool EnableEmotes = true;             // NPC gestures: idle emotes, greeting, quest accept / progress / turn-in
	float NpcAwakeDistance = 80.0;         // idle emotes only play with a player within this many metres
	bool EnableJournalKey = true;          // the journal hotkey opens the menu away from an NPC (read-only)
	string DiscordWebhookUrl = "";
	string IconPath = "";             // icon pack: texture folder with the same file names as EDZ_Quests/gui/textures/ (e.g. "MyQuestIcons/gui/textures/"), empty = built-in
	bool WebhookOnQuestComplete = false;
	bool EnableLevels = false;             // experience and tiers: quests give Experience, Levels[] turns it into tiers, RequiredLevel locks quests
	int DefaultExperience = 0;             // XP for a quest whose own Experience is 0 (so every quest counts once levels are on)
	bool ExperienceOnRepeat = true;        // false = a repeatable quest gives XP only the first time it is completed
	bool AnnounceLevelsToAll = true;       // everyone online is told when someone reaches a tier
	bool WebhookOnLevelUp = false;
	ref array<ref EDZ_QLevelDef> Levels;   // tiers in order: Name, XP needed, Rewards
	bool WebhookOnAchievement = true;
	string WebhookServerName = "My DayZ server";
	ref TStringArray AdminUIDs;
	ref TStringArray StaticObjectSets;     // ObjectSets\<name>.json spawned at server start and kept

	void EDZ_QSettings()
	{
		AdminUIDs = new TStringArray;
		StaticObjectSets = new TStringArray;
		Levels = new array<ref EDZ_QLevelDef>;
	}
}

class EDZ_QItem
{
	string ClassName;
	int Quantity = 1;                  // stack size for stackables (money, ammo, rags), number of copies otherwise
	int Fill;                          // how full each copy is in the item's own units (pills, ml, rounds, charge); 0 = as spawned, -1 = empty (the JSON reader gives a missing int 0, so 0 must mean untouched)
	ref TStringArray Attachments;      // class names fitted to the item (slot first, else inside); kept for older files
	ref array<ref EDZ_QItem> Items;    // items inside or on this item, same shape again: a bottle in a kit, a battery in a scope

	void EDZ_QItem()
	{
		Attachments = new TStringArray;
		Items = new array<ref EDZ_QItem>;
	}

	static EDZ_QItem Make(string cls, int qty)
	{
		EDZ_QItem it = new EDZ_QItem;
		it.ClassName = cls;
		it.Quantity = qty;
		return it;
	}
}

class EDZ_QObjectiveDef
{
	string Type = "travel";            // travel | collect | deliver | kill | action | craft | talk | drive | stat | stash | spawn
	string Text;                       // shown in the journal and HUD; auto-generated when empty
	ref TStringArray Classes;          // kill: class names / "infected" "animal" "player" "ai"; collect/deliver: item classes; action: action class names; craft: recipe names; drive: vehicle classes
	ref TStringArray Targets;          // action only: the thing the action was used on (class names), empty = any
	ref TStringArray Weapons;          // kill only: weapon classes (or their parents) the kill must be made with, empty = any
	int Count = 1;
	vector Position;                   // travel: the place; kill: optional area centre (with Radius > 0)
	float Radius = 20.0;
	string NPC;                        // talk: the NPC id to speak to
	string Stat;                       // stat: the stat key to grow by Count while the quest is active
	bool Consume = true;               // collect/deliver: take the items at the turn-in
	bool Marker = true;                // show the position on HUD and map
	bool Hidden;                       // text hidden until it becomes the active objective
	ref array<vector> Positions;       // stash: possible spots, one is picked per player (Position is used when empty)
	ref array<ref EDZ_QItem> Loot;     // stash: what is inside
	string ObjectSet;                  // ObjectSets\<name>.json or .map spawned while this objective is active for anyone
	string Loadout;                    // spawn, eai: units only: Expansion loadout file name
	string Faction = "West";          // spawn, eai: units only: Expansion faction
	bool Shared;                       // spawn: one set per spot for everyone who has it active, kills credit all of them within Radius + 30 m; kill: any player's kill credits everyone within Radius + 30 m who has it active

	void EDZ_QObjectiveDef()
	{
		Classes = new TStringArray;
		Targets = new TStringArray;
		Weapons = new TStringArray;
		Positions = new array<vector>;
		Loot = new array<ref EDZ_QItem>;
	}

	bool HasPosition()
	{
		return Position != vector.Zero;
	}
}

class EDZ_QQuestDef
{
	string ID;                         // unique key, never rename once players have progress
	string Name;
	string Category = "Side";          // Main | Side | Daily | Weekly | Hidden - free text, shown in the menu
	string Description;
	string GiverNPC;                   // NPC id; empty = not offered by an NPC (AutoAccept quests)
	string TurnInNPC;                  // NPC id; empty = the giver; "any" = any NPC
	ref TStringArray Prerequisites;    // quest ids that must be completed first
	ref TStringArray RequiredAchievements;
	string Repeat = "none";            // none | daily | weekly | cooldown | always
	int CooldownSeconds = 0;           // Repeat = cooldown
	int MaxCompletions = 0;            // 0 = unlimited (repeatables)
	bool Sequential = true;            // objectives in order; false = all at once
	int TimeLimitSeconds = 0;          // 0 = none; expires the active quest
	bool AutoAccept;                   // given to every eligible player on connect (welcome quests, story hooks)
	bool AutoComplete;                 // completes the moment the last objective is done, no turn-in
	bool AbandonAllowed = true;
	bool CancelOnDeath;                // 1 = dying with the quest active fails it (progress lost, start items taken back)
	string FollowUp;                   // quest id offered/accepted automatically on completion
	string ObjectSet;                  // ObjectSets\<name>.json or .map spawned while anyone has this quest active
	bool Hidden;                       // not listed until prerequisites are met
	int Experience;                    // XP given at completion, 0 = Settings.DefaultExperience (needs EnableLevels)
	int RequiredLevel;                 // tier needed to accept, 0 = none; counts as a prerequisite, so Hidden quests stay hidden below it
	int HardlineReputation;            // DayZ Expansion Hardline only: reputation paid at completion (a minus number takes it away); ignored without Hardline
	int RequiredHardlineReputation;    // DayZ Expansion Hardline only: reputation needed to accept, 0 = none; counts as a prerequisite; ignored without Hardline
	ref array<ref EDZ_QObjectiveDef> Objectives;
	ref array<ref EDZ_QItem> Rewards;
	ref array<ref EDZ_QItem> RewardChoices;  // optional: the player keeps RewardPicks of these, on top of everything in Rewards
	int RewardPicks = 1;               // how many of RewardChoices the player keeps
	ref array<ref EDZ_QItem> StartItems;  // handed over on accept (a note to deliver, a key...), taken back on abandon
	string AcceptText;                 // NPC dialogue when accepted
	string ProgressText;               // NPC dialogue while active
	string CompleteText;               // NPC dialogue at the turn-in
	string AcceptSound;                // sound set names (CfgSoundSets) played on the NPC, empty = silent
	string ProgressSound;
	string CompleteSound;
	string AcceptEmote;                // emote names played on the NPC, see EDZ_QEmotes (greeting, thumb, salute, clap...), empty = none
	string ProgressEmote;
	string CompleteEmote;

	void EDZ_QQuestDef()
	{
		Prerequisites = new TStringArray;
		RequiredAchievements = new TStringArray;
		Objectives = new array<ref EDZ_QObjectiveDef>;
		Rewards = new array<ref EDZ_QItem>;
		RewardChoices = new array<ref EDZ_QItem>;
		StartItems = new array<ref EDZ_QItem>;
	}

	string TurnIn()
	{
		if (TurnInNPC == "")
			return GiverNPC;
		return TurnInNPC;
	}

	// how many of RewardChoices the player picks. 0 = nothing to choose: there is no list, or the list is no longer
	// than the picks, and then all of it is simply paid with Rewards
	int ChoicePicks()
	{
		if (!RewardChoices || RewardChoices.Count() == 0)
			return 0;
		int picks = RewardPicks;
		if (picks < 1)
			picks = 1;
		if (picks >= RewardChoices.Count())
			return 0;
		return picks;
	}
}

class EDZ_QQuests
{
	int ConfigVersion = 1;
	ref array<ref EDZ_QQuestDef> Quests;

	void EDZ_QQuests()
	{
		Quests = new array<ref EDZ_QQuestDef>;
	}
}

class EDZ_QNPCDef
{
	string ID;                         // referenced by quests (GiverNPC / TurnInNPC / talk objectives)
	string Name;
	string ClassName = "EDZ_QuestNPC";
	vector Position;
	vector Orientation;
	ref TStringArray Clothing;
	string InHands;
	string Greeting;                   // shown at the top of the menu
	string GreetingSound;              // sound set played when a player opens the menu
	ref TStringArray IdleEmotes;       // random gestures while nobody talks to the NPC (same names as AcceptEmote), empty = stands still
	float IdleEverySeconds = 30;       // average gap between idle gestures
	float IdleHoldSeconds = 6;         // how long a held pose (sit, watching, salute...) lasts
	string GreetEmote = "greeting";    // gesture when a player opens the menu, empty = none
	bool FacePlayer = true;            // turn towards players who come close
	float FaceDistance = 6.0;
	vector VehicleSpawn;               // where a vehicle reward is placed, 0 0 0 = this NPC cannot hand out vehicles
	vector VehicleSpawnOrientation;
	string MapMarker = "always";      // always | never | discovered (shown once this player has talked to the NPC, holds a quest handing in here, or completed one it gave)
	ref array<vector> Route;           // waypoints walked in order and looped; empty = stands at Position (unless ZoneRadius)
	ref TStringArray RouteEmotes;      // per Route spot, in order: gesture held during that pause; "" = TaskEmote, "none" = no gesture there
	ref array<float> RouteDwell;       // per Route spot, in order: seconds to pause there; 0 = DwellSeconds
	float ZoneRadius;                  // > 0 and no Route: wanders to random spots within this radius of Position
	int WalkSpeed = 1;                 // 1 walk, 2 jog
	float DwellSeconds = 20;           // pause at each spot
	string TaskEmote;                  // gesture held during the pause at each spot, empty = none
	string Prompt = "";                // a static object as the giver (ClassName = any static object class): what its F prompt says, empty = Read

	void EDZ_QNPCDef()
	{
		Clothing = new TStringArray;
		IdleEmotes = new TStringArray;
		Route = new array<vector>;
		RouteEmotes = new TStringArray;
		RouteDwell = new array<float>;
	}
}

class EDZ_QNPCs
{
	int ConfigVersion = 1;
	ref array<ref EDZ_QNPCDef> NPCs;

	void EDZ_QNPCs()
	{
		NPCs = new array<ref EDZ_QNPCDef>;
	}
}

// the five steps a tiered medal can have: names, text colours and textures (shared by the server's notifications and the menu)
class EDZ_QMedals
{
	static const int MAX_TIERS = 5;

	static string Word(int tier)
	{
		if (tier == 1)
			return "Bronze";
		if (tier == 2)
			return "Silver";
		if (tier == 3)
			return "Gold";
		if (tier == 4)
			return "Platinum";
		if (tier == 5)
			return "Diamond";
		return "";
	}

	// text colour of a step (ARGB), close to the metal of its medal
	static int Colour(int tier)
	{
		if (tier == 1)
			return 0xFFD08C5C;
		if (tier == 2)
			return 0xFFC8CDD4;
		if (tier == 3)
			return 0xFFF0C84A;
		if (tier == 4)
			return 0xFF8ED6CF;
		if (tier == 5)
			return 0xFF8DB6FF;
		return 0xFFE8C27A;
	}

	// the eight medals that ship with the mod; only these have a colour twin per step (medal_skull_t1 .. _t5)
	static bool BuiltIn(string icon)
	{
		if (icon == "medal_skull" || icon == "medal_boot" || icon == "medal_fish" || icon == "medal_wheel")
			return true;
		return icon == "medal_tools" || icon == "medal_rifles" || icon == "medal_compass" || icon == "medal_hourglass";
	}

	// true when the texture of this step is the mod's own colour twin (never looked up in an icon pack)
	static bool Twin(string icon, string tierIcon, int tier)
	{
		if (tierIcon != "")
			return false;
		return tier >= 1 && tier <= MAX_TIERS && BuiltIn(icon);
	}

	// texture name (no folder, no extension) of a medal at a step: the step's own Icon when it names one, the colour
	// twin for a built-in medal, else the medal's Icon as it is (a custom medal keeps its look, the label tells the step)
	static string Texture(string icon, string tierIcon, int tier)
	{
		if (tierIcon != "")
			return tierIcon;
		if (Twin(icon, tierIcon, tier))
			return icon + "_t" + tier.ToString();
		return icon;
	}
}

// one step of a tiered medal (Achievements.json, Tiers)
class EDZ_QAchievementTier
{
	string Name = "";                  // what the step is called; empty = Bronze, Silver, Gold, Platinum, Diamond by position
	int Threshold;                     // the count this step needs, on the medal's Stat (or its own count when it has Classes / Weapons)
	int Experience;                    // XP given when this step is earned (needs EnableLevels)
	ref array<ref EDZ_QItem> Rewards;  // given when this step is earned
	string Icon = "";                  // own medal texture for this step; empty = the medal's Icon in the step's colour

	void EDZ_QAchievementTier()
	{
		Rewards = new array<ref EDZ_QItem>;
	}
}

class EDZ_QAchievementDef
{
	string ID;
	string Name;
	string Description;
	string Category = "General";
	string Stat;                       // stat key, see EDZ_QConst.STAT_*
	int Threshold = 1;
	bool Hidden;                       // not shown until earned
	string Icon = "";                  // medal texture: medal_skull, medal_boot, medal_fish, medal_wheel, medal_tools, medal_rifles, medal_compass, medal_hourglass; empty = picked from the stat
	bool Announce = true;
	int Experience;                    // XP given when earned (needs EnableLevels)
	ref array<ref EDZ_QItem> Rewards;
	ref TStringArray Classes;          // kill stats only: what the kill must be (class names, or infected / animal / player / ai); empty = anything the Stat counts
	ref TStringArray Weapons;          // kill stats only: weapon classes (or parents) the kill must be made with; empty = any
	ref array<ref EDZ_QAchievementTier> Tiers;   // optional steps, up to five: the medal is earned again at each one; when set, Threshold / Experience / Rewards above are not used

	void EDZ_QAchievementDef()
	{
		Rewards = new array<ref EDZ_QItem>;
		Classes = new TStringArray;
		Weapons = new TStringArray;
		Tiers = new array<ref EDZ_QAchievementTier>;
	}

	// ---- tiered medals: steps are numbered from 1 ----

	int TierCount()
	{
		if (!Tiers)
			return 0;
		int n = Tiers.Count();
		if (n > EDZ_QMedals.MAX_TIERS)
			n = EDZ_QMedals.MAX_TIERS;
		return n;
	}

	bool Tiered()
	{
		return TierCount() > 0;
	}

	// the count a step needs; a missing or zero Threshold counts as 1 (the JSON reader leaves a missing number at 0)
	int TierThreshold(int tier)
	{
		if (tier < 1 || tier > TierCount())
			return 0;
		int t = Tiers[tier - 1].Threshold;
		if (t < 1)
			t = 1;
		return t;
	}

	string TierName(int tier)
	{
		if (tier < 1 || tier > TierCount())
			return "";
		string s = Tiers[tier - 1].Name;
		if (s != "")
			return s;
		return EDZ_QMedals.Word(tier);
	}

	string TierIcon(int tier)
	{
		if (tier < 1 || tier > TierCount())
			return "";
		return Tiers[tier - 1].Icon;
	}

	// where a player's step of this medal is kept (Stats, next to the counters): 0 or absent = none yet
	string TierKey()
	{
		return "medal_" + ID;
	}

	// a kill medal with a Classes or Weapons list counts on its own key (ach_<ID>) instead of the plain Stat
	bool Filtered()
	{
		if (Classes.Count() == 0 && Weapons.Count() == 0)
			return false;
		return Stat.IndexOf("kills_") == 0;
	}

	string CountKey()
	{
		if (Filtered())
			return "ach_" + ID;
		return Stat;
	}
}

class EDZ_QAchievements
{
	int ConfigVersion = 1;
	ref array<ref EDZ_QAchievementDef> Entries;

	void EDZ_QAchievements()
	{
		Entries = new array<ref EDZ_QAchievementDef>;
	}
}

// ---------------- per-player persistent state (Players\<uid>.json) ----------------

class EDZ_QObjectiveProgress
{
	int Index;
	int Count;
	int Start;                         // stat objectives: the stat value when the quest was accepted
	bool Done;
	vector StashPos;                   // stash objectives: the spot picked for this player
}

class EDZ_QActive
{
	string QuestID;
	int AcceptedAt;
	ref array<ref EDZ_QObjectiveProgress> Objectives;

	void EDZ_QActive()
	{
		Objectives = new array<ref EDZ_QObjectiveProgress>;
	}
}

class EDZ_QCompleted
{
	string QuestID;
	int Count;
	int LastAt;
}

class EDZ_QStat
{
	string Key;
	int Value;
}

class EDZ_QPendingReward
{
	string Source;
	string Date;
	ref array<ref EDZ_QItem> Items;
	ref array<ref EDZ_QItem> Choices;  // a reward choice still to make (the quest finished without a turn-in): the player keeps Picks of these
	int Picks;

	void EDZ_QPendingReward()
	{
		Items = new array<ref EDZ_QItem>;
		Choices = new array<ref EDZ_QItem>;
	}

	bool IsChoice()
	{
		return Choices && Choices.Count() > 0;
	}

	// picks allowed from Choices, kept inside 1..count whatever the file says
	int ChoicePicks()
	{
		if (!IsChoice())
			return 0;
		int picks = Picks;
		if (picks < 1)
			picks = 1;
		if (picks > Choices.Count())
			picks = Choices.Count();
		return picks;
	}

	string Summary()
	{
		if (IsChoice())
			return Source + " (" + Date + "): choose " + ChoicePicks().ToString() + " of " + Choices.Count().ToString();
		return Source + " (" + Date + "): " + EDZ_QUtil.ItemSummary(Items);
	}
}

class EDZ_QPlayerData
{
	string UID;
	string Name;
	ref array<ref EDZ_QActive> Active;
	ref array<ref EDZ_QCompleted> Completed;
	ref array<ref EDZ_QStat> Stats;
	ref TStringArray Earned;
	ref array<ref EDZ_QPendingReward> Pending;
	string Tracked;
	ref TStringArray Met;              // NPC ids this player has talked to (MapMarker "discovered")
	int FirstSeenAt;
	int LastSeenAt;

	void EDZ_QPlayerData()
	{
		Active = new array<ref EDZ_QActive>;
		Completed = new array<ref EDZ_QCompleted>;
		Stats = new array<ref EDZ_QStat>;
		Earned = new TStringArray;
		Pending = new array<ref EDZ_QPendingReward>;
		Met = new TStringArray;
	}

	int GetStat(string key)
	{
		for (int i = 0; i < Stats.Count(); i++)
		{
			if (Stats[i].Key == key)
				return Stats[i].Value;
		}
		return 0;
	}

	int AddStat(string key, int delta)
	{
		for (int i = 0; i < Stats.Count(); i++)
		{
			if (Stats[i].Key == key)
			{
				Stats[i].Value += delta;
				return Stats[i].Value;
			}
		}
		EDZ_QStat s = new EDZ_QStat;
		s.Key = key;
		s.Value = delta;
		Stats.Insert(s);
		return delta;
	}

	void SetStat(string key, int value)
	{
		AddStat(key, value - GetStat(key));
	}

	EDZ_QActive FindActive(string questId)
	{
		for (int i = 0; i < Active.Count(); i++)
		{
			if (Active[i].QuestID == questId)
				return Active[i];
		}
		return null;
	}

	EDZ_QCompleted FindCompleted(string questId)
	{
		for (int i = 0; i < Completed.Count(); i++)
		{
			if (Completed[i].QuestID == questId)
				return Completed[i];
		}
		return null;
	}

	bool HasCompleted(string questId)
	{
		return FindCompleted(questId) != null;
	}

	bool HasAchievement(string id)
	{
		return Earned.Find(id) >= 0;
	}
}

// ---------------- network payloads (server -> client) ----------------

class EDZ_QObjectiveInfo
{
	int Index;
	string Type;
	string Text;
	int Count;
	int Target;
	bool Done;
	bool Active;                       // the one(s) currently counting
	bool HasPos;
	vector Pos;
	float Radius;
}

// DayZ Editor export (.dze saved as .json): only these fields are read
class EDZ_QEditorObject
{
	string Type;
	string DisplayName;
	vector Position;
	vector Orientation;
	float Scale = 1.0;
	int Flags;
	bool EditorOnly;
}

class EDZ_QEditorFile
{
	string MapName;
	vector CameraPosition;
	ref array<ref EDZ_QEditorObject> EditorObjects;
	ref array<ref EDZ_QEditorObject> EditorDeletedObjects;

	void EDZ_QEditorFile()
	{
		EditorObjects = new array<ref EDZ_QEditorObject>;
		EditorDeletedObjects = new array<ref EDZ_QEditorObject>;
	}
}

class EDZ_QRewardInfo
{
	string ClassName;
	string Name;
	int Quantity;
}

class EDZ_QNpcMark
{
	string Name;
	vector Pos;
	string Kind;                       // available | turnin | npc
}

// a static object the server placed as a quest giver: where it stands and what its F prompt says. Sent to every player
// whatever the giver's MapMarker says, because the prompt has to work on a giver that is not on the map yet.
class EDZ_QGiverSpot
{
	vector Pos;
	string Prompt;
}

class EDZ_QQuestInfo
{
	string ID;
	string Name;
	string Category;
	string Description;
	string State;                      // EDZ_QConst.ST_*
	string GiverName;
	string TurnInName;
	string RepeatText;                 // "Daily", "Weekly", "Every 2 h", ""
	string RewardSummary;
	string Dialogue;                   // accept / progress / complete text depending on state
	int TimeLeft = -1;                 // seconds, -1 = no limit
	int AvailableIn = -1;              // seconds until a repeatable can be taken again, -1 = now / never
	bool CanAbandon = true;
	bool CancelOnDeath;
	bool HereGiver;                    // this NPC gives it
	bool HereTurnIn;                   // this NPC takes it
	int Experience;                    // XP at completion (0 when levels are off)
	int RequiredLevel;                 // tier needed (0 = none)
	int HardlineReputation;            // Expansion Hardline reputation at completion (0 when Hardline reputation is not in use on this server)
	int RequiredHardlineReputation;    // Expansion Hardline reputation needed (0 = none, or not in use)
	int RewardCount;                   // number of reward items (the list entry carries no RewardItems until the card is fetched)
	bool Full;                         // 1 = description, dialogue, objectives and reward items are present (card payload)
	int ChoiceCount;                   // reward options the player picks from, 0 = no choice (0.9.0; the list entry carries the count only)
	int ChoicePicks;                   // how many of them the player keeps
	ref array<ref EDZ_QRewardInfo> RewardItems;
	ref array<ref EDZ_QRewardInfo> ChoiceItems;   // the options, card payload only
	ref array<ref EDZ_QObjectiveInfo> Objectives;

	void EDZ_QQuestInfo()
	{
		Objectives = new array<ref EDZ_QObjectiveInfo>;
		RewardItems = new array<ref EDZ_QRewardInfo>;
		ChoiceItems = new array<ref EDZ_QRewardInfo>;
	}
}

// a reward choice waiting under Collect rewards (a quest that finished without a turn-in)
class EDZ_QChoiceInfo
{
	int Index;                         // position in the player's pending list, sent back with the pick
	string Source;
	int Picks;
	ref array<ref EDZ_QRewardInfo> Items;

	void EDZ_QChoiceInfo()
	{
		Items = new array<ref EDZ_QRewardInfo>;
	}
}

class EDZ_QAchievementInfo
{
	string ID;
	string Name;
	string Description;
	string Category;
	string Icon;
	int Progress;
	int Threshold;
	bool Done;
	string RewardSummary;
	// tiered medals (0.9.0). An older client ignores these and shows Progress / Threshold / Done as it always did.
	int Tiers;                         // steps this medal has, 0 = a plain medal
	int Tier;                          // steps this player has earned
	string TierName;                   // name of the step earned, "" before the first
	string NextName;                   // name of the step being worked on, "" when all are earned
	string TierIcon;                   // the texture that step names for itself, "" = the medal's Icon in the step's colour
}

// the Achievements tab payload, sent on request (S2C_ACH)
class EDZ_QAchList
{
	ref array<ref EDZ_QAchievementInfo> AchievementInfos;
	void EDZ_QAchList()
	{
		AchievementInfos = new array<ref EDZ_QAchievementInfo>;
	}
}
class EDZ_QMenuData
{
	string NpcID;                      // "" = journal (no NPC)
	string NpcName;
	string Greeting;
	bool IsAdmin;
	string Status;
	string Tracked;
	ref array<ref EDZ_QQuestInfo> Quests;
	ref array<ref EDZ_QAchievementInfo> AchievementInfos;   // empty in the menu payload; filled by S2C_ACH on the client
	bool AchLoaded;                    // client side: the achievement list arrived for this menu data
	ref array<string> Pending;
	ref array<ref EDZ_QChoiceInfo> PendingChoices;          // the pending entries that are a choice still to make (0.9.0)
	ref array<ref EDZ_QStat> Stats;
	bool Levels;                       // Settings.EnableLevels
	int Level;                         // this player's tier
	string LevelName;                  // "Tier 2 - Scavenger"
	int XP;
	int NextXP = -1;                   // XP needed for the next tier, -1 at the top
	int LevelXP;                       // XP where the current tier started (bar runs from here to NextXP)
	string NextLevelName;              // "Tier 3 - Survivor", empty at the top
	bool Hardline;                     // Expansion Hardline reputation is in use on this server
	int HardlineReputation;            // this player's reputation there

	void EDZ_QMenuData()
	{
		Quests = new array<ref EDZ_QQuestInfo>;
		AchievementInfos = new array<ref EDZ_QAchievementInfo>;
		Pending = new array<string>;
		PendingChoices = new array<ref EDZ_QChoiceInfo>;
		Stats = new array<ref EDZ_QStat>;
	}

	EDZ_QQuestInfo Find(string id)
	{
		foreach (EDZ_QQuestInfo q : Quests)
		{
			if (q.ID == id)
				return q;
		}
		return null;
	}
}

class EDZ_QStateQuest
{
	int PNHTimeLeft = -1;
	int PNHAcceptedAt;
	string ID;
	string Name;
	bool Complete;
	ref array<ref EDZ_QObjectiveInfo> Objectives;

	void EDZ_QStateQuest()
	{
		Objectives = new array<ref EDZ_QObjectiveInfo>;
	}
}

class EDZ_QStateData
{
	string Tracked;
	bool HudTracker;
	bool HudMarker;
	bool MapMarkers;
	string IconPath;                               // Settings.IconPath, so clients draw the server's icon pack
	ref array<ref EDZ_QNpcMark> Npcs;              // quest givers for the map: Kind available / turnin / npc
	ref array<ref EDZ_QStateQuest> Quests;
	ref array<ref EDZ_QGiverSpot> Spots;           // static objects placed as quest givers (an older client ignores this)

	void EDZ_QStateData()
	{
		Quests = new array<ref EDZ_QStateQuest>;
		Npcs = new array<ref EDZ_QNpcMark>;
		Spots = new array<ref EDZ_QGiverSpot>;
	}

	EDZ_QStateQuest TrackedQuest()
	{
		foreach (EDZ_QStateQuest q : Quests)
		{
			if (q.ID == Tracked)
				return q;
		}
		if (Quests.Count() > 0)
			return Quests[0];
		return null;
	}
}

// ---------------- JSON ----------------

// Typed template: JsonSerializer works from the DECLARED type, a generic Class reference writes "{}".
class EDZ_QJson<Class T>
{
	static string Save(T obj)
	{
		JsonSerializer js = new JsonSerializer;
		string result;
		js.WriteToString(obj, false, result);
		return result;
	}

	static bool Load(string json, T obj)
	{
		JsonSerializer js = new JsonSerializer;
		string error;
		if (!js.ReadFromString(obj, json, error))
		{
			Print("[EDZ_Quests] JSON parse error: " + error);
			return false;
		}
		return true;
	}

	// config files may carry // comments (whole lines or after a value); they are removed before parsing
	static bool LoadFile(string path, T obj)
	{
		FileHandle fh = OpenFile(path, FileMode.READ);
		if (!fh)
		{
			Print("[EDZ_Quests] cannot open " + path);
			return false;
		}
		string json = "";
		string line;
		bool first = true;
		while (FGets(fh, line) >= 0)
		{
			if (first)
			{
				// a UTF-8 BOM (EF BB BF) from a text editor would otherwise fail the parse with a cryptic error
				if (line.Length() >= 3 && line.Get(0).ToAscii() == 239 && line.Get(1).ToAscii() == 187 && line.Get(2).ToAscii() == 191)
					line = line.Substring(3, line.Length() - 3);
				first = false;
			}
			json += StripComment(line) + "\n";
		}
		CloseFile(fh);
		if (!Load(json, obj))
		{
			Print("[EDZ_Quests] ... in " + path);
			return false;
		}
		return true;
	}

	// pretty JSON with a "// note" appended to the first occurrence of every key listed in notes
	static void SaveFile(string path, T obj, map<string, string> notes, string header)
	{
		JsonSerializer js = new JsonSerializer;
		string text;
		if (!js.WriteToString(obj, true, text) || text == "")
		{
			Print("[EDZ_Quests] could not serialize " + path + ", file left as it was");
			return;
		}
		FileHandle fh = OpenFile(path, FileMode.WRITE);
		if (!fh)
		{
			Print("[EDZ_Quests] cannot write " + path);
			return;
		}
		if (header != "")
			FPrintln(fh, "// " + header);
		TStringArray raw = new TStringArray;
		text.Split("\n", raw);
		TStringArray lines = Compact(raw);
		TStringArray done = new TStringArray;
		foreach (string l : lines)
		{
			string outLine = EDZ_QNumbers.Tidy(l);
			if (notes)
			{
				string key = KeyOf(l);
				if (key != "" && notes.Contains(key) && done.Find(key) < 0)
				{
					done.Insert(key);
					outLine = l + "   // " + notes.Get(key);
				}
			}
			FPrintln(fh, outLine);
		}
		CloseFile(fh);
	}

	// short lists of plain values ([x, y, z], clothing, emote names...) on one line, as tools/tidy_json.ps1 writes them
	static TStringArray Compact(TStringArray raw)
	{
		TStringArray res = new TStringArray;
		int n = raw.Count();
		int i = 0;
		while (i < n)
		{
			string l = raw[i];
			string t = l.Trim();
			bool opens = t.Length() > 0 && t.Substring(t.Length() - 1, 1) == "[";
			if (opens)
			{
				int j = i + 1;
				string items = "";
				bool ok = true;
				int count = 0;
				while (j < n)
				{
					string tj = raw[j].Trim();
					if (tj.Length() > 0 && tj.Get(0) == "]")
						break;
					string first = "";
					string last = "";
					if (tj.Length() > 0)
					{
						first = tj.Get(0);
						last = tj.Substring(tj.Length() - 1, 1);
					}
					if (tj == "" || first == "{" || first == "[" || last == "{" || last == "[")
					{
						ok = false;
						break;
					}
					if (items != "")
						items += " ";
					items += tj;
					count++;
					j++;
				}
				if (ok && j < n && count > 0 && count <= 12 && items.Length() <= 100)
				{
					res.Insert(l + items + raw[j].Trim());
					i = j + 1;
					continue;
				}
			}
			res.Insert(l);
			i++;
		}
		return res;
	}

	static string StripComment(string line)
	{
		bool inStr = false;
		int n = line.Length();
		for (int i = 0; i < n; i++)
		{
			int c = line.Get(i).ToAscii();
			if (inStr)
			{
				if (c == 92)
				{
					i++;
					continue;
				}
				if (c == 34)
					inStr = false;
				continue;
			}
			if (c == 34)
			{
				inStr = true;
				continue;
			}
			if (c == 47 && i + 1 < n && line.Get(i + 1).ToAscii() == 47)
				return line.Substring(0, i);
		}
		return line;
	}

	static string KeyOf(string line)
	{
		string t = line.Trim();
		if (t.Length() < 3 || t.Get(0) != "\"")
			return "";
		int end = t.IndexOfFrom(1, "\"");
		if (end < 1)
			return "";
		string rest = t.Substring(end + 1, t.Length() - end - 1);
		rest = rest.Trim();
		if (rest.Length() == 0 || rest.Get(0) != ":")
			return "";
		return t.Substring(1, end - 1);
	}
}

// explanations written next to every entry of the config files (first occurrence of each key)
class EDZ_QNotes
{
	static const string HEADER = "EDZ Quests. Anything after // is a comment and is ignored by the mod. 1 = on, 0 = off. Reload with the Admin tab or a restart.";

	static map<string, string> Settings()
	{
		map<string, string> m = new map<string, string>;
		m.Insert("ConfigVersion", "leave as is");
		m.Insert("AutoUpdateFiles", "1 = when a mod update adds fields, the mod rewrites your Settings, Quests, NPCs and Achievements files itself with the new fields and their notes, once, after copying the files as they were to EDZ_Quests\\Backup; your own // comments and unknown fields are not carried over. 0 = it never rewrites a file you have; fields a file lacks simply count as their defaults");
		m.Insert("TickSeconds", "engine update interval in seconds (travel checks, time limits)");
		m.Insert("InventoryCheckSeconds", "how often collect objectives count the player's inventory");
		m.Insert("DistanceSampleSeconds", "distance stat sampling interval");
		m.Insert("StatSaveSeconds", "how often changed player files are written (also on every quest event and on disconnect)");
		m.Insert("NpcTalkDistance", "metres from which the F prompt on a quest NPC appears");
		m.Insert("MaxActiveQuests", "how many quests a player can hold at once");
		m.Insert("RewardsToInventory", "1 = rewards go straight into the inventory when on foot; otherwise they wait at any NPC under Collect");
		m.Insert("AnnounceAchievementsToAll", "1 = everyone online is told when someone earns an achievement");
		m.Insert("AnnounceQuestsToAll", "1 = everyone online is told when someone completes a quest");
		m.Insert("ShowHudTracker", "1 = tracked quest and its objectives on screen");
		m.Insert("ShowHudMarker", "1 = chevron over the tracked objective's position");
		m.Insert("ShowMapMarkers", "1 = active objective positions on the map");
		m.Insert("EnableVoice", "1 = play the sound sets named in Quests.json / NPCs.json on the NPC");
		m.Insert("VoiceDistance", "players within this many metres of the NPC hear the line");
		m.Insert("EnableEmotes", "1 = NPCs gesture: idle emotes, greeting, quest accept / progress / turn-in");
		m.Insert("NpcAwakeDistance", "idle emotes only play with a player within this many metres");
		m.Insert("EnableJournalKey", "1 = the journal key (default O) opens the quest log anywhere, read only");
		m.Insert("DiscordWebhookUrl", "full https://discord.com/api/webhooks/<id>/<token>, empty = off");
		m.Insert("IconPath", "icon pack: folder of a client-side PBO with the same file names as EDZ_Quests/gui/textures/ (mk_*, cat_*, ico_*, medal_*), e.g. \"MyQuestIcons/gui/textures/\"; empty = the built-in icons. See iconpack/README-ICONS.md");
		m.Insert("WebhookOnQuestComplete", "1 = post every quest completion");
		m.Insert("EnableLevels", "1 = experience and tiers: quests give Experience, Levels below turn it into tiers, a quest's RequiredLevel locks it until then");
		m.Insert("DefaultExperience", "XP for a quest whose own Experience is 0, so every quest counts once levels are on");
		m.Insert("ExperienceOnRepeat", "0 = a repeatable quest gives XP only the first time");
		m.Insert("AnnounceLevelsToAll", "1 = everyone online is told when someone reaches a tier");
		m.Insert("WebhookOnLevelUp", "1 = post tier-ups to Discord");
		m.Insert("Levels", "the tiers in order (first entry = Tier 1): Name, XP needed in total, Rewards given on reaching it. Tier 0 is the start");
		m.Insert("Name", "tier name, shown as Tier n - Name; empty = the number alone");
		m.Insert("Rewards", "items handed over on reaching the tier: ClassName, Quantity, Fill, Attachments, Items");
		m.Insert("XP", "total experience needed to reach this tier");
		m.Insert("WebhookOnAchievement", "1 = post achievements");
		m.Insert("WebhookServerName", "name shown in the Discord message");
		m.Insert("AdminUIDs", "who sees the Admin tab: Steam64 or hashed DayZ ids, \"ID\", \"ID\"");
		m.Insert("StaticObjectSets", "names of ObjectSets\\<name>.json (DayZ Editor JSON export) or .map (Expansion object spawner lines) spawned at server start and kept, e.g. a quest camp");
		return m;
	}

	static map<string, string> Quests()
	{
		map<string, string> m = new map<string, string>;
		m.Insert("Quests", "the quest list; a quest can also live in its own file under Quests\\<id>.json (admin: export <id|all>), which overrides the entry with the same ID here");
		m.Insert("ID", "unique key, used in Prerequisites, FollowUp and player files; never rename once people have progress");
		m.Insert("Name", "shown in the menu, journal and HUD");
		m.Insert("Category", "free text shown with the quest: Main, Side, Daily, Weekly...");
		m.Insert("Description", "the long text on the quest card");
		m.Insert("GiverNPC", "ID of the NPC that offers it (see NPCs.json); empty = nobody, use with AutoAccept");
		m.Insert("TurnInNPC", "ID of the NPC that takes it; empty = the giver; any = any quest NPC");
		m.Insert("Prerequisites", "quest IDs that must be completed first, \"id\", \"id\"");
		m.Insert("RequiredAchievements", "achievement IDs the player must hold first; \"id#3\" = at least step 3 of a tiered medal");
		m.Insert("Repeat", "none | daily | weekly | cooldown | always");
		m.Insert("CooldownSeconds", "Repeat = cooldown: seconds between completions");
		m.Insert("MaxCompletions", "repeatables: stop after this many, 0 = unlimited");
		m.Insert("Sequential", "1 = objectives must be done in order; 0 = all count at once");
		m.Insert("TimeLimitSeconds", "seconds from accept to finish, 0 = none");
		m.Insert("AutoAccept", "1 = every eligible player gets it on connect (welcome quests, story hooks)");
		m.Insert("AutoComplete", "1 = completes the moment the last objective is done, no turn-in needed");
		m.Insert("CancelOnDeath", "1 = dying with the quest active fails it; progress is lost and it can be taken again");
		m.Insert("AbandonAllowed", "0 = the player cannot drop it from the journal");
		m.Insert("FollowUp", "quest ID started automatically when this one completes, empty = none");
		m.Insert("ObjectSet", "ObjectSets\\<name>.json (DayZ Editor JSON export) or .map (Expansion object spawner lines) that exists in the world while anyone has this quest active, removed when nobody does");
		m.Insert("Hidden", "1 = not listed until the prerequisites are met");
		m.Insert("Experience", "XP given at completion when EnableLevels is on; 0 = Settings.DefaultExperience");
		m.Insert("RequiredLevel", "tier needed to accept (see Settings Levels), 0 = none; counts as a prerequisite");
		m.Insert("HardlineReputation", "DayZ Expansion Hardline only: reputation paid at every completion, a minus number takes it away. Leave 0 on a server without Expansion Hardline; it is ignored unless that mod is loaded with UseReputation on");
		m.Insert("RequiredHardlineReputation", "DayZ Expansion Hardline only: reputation the player needs to accept, 0 = none; counts as a prerequisite. Ignored (the quest is open) unless Expansion Hardline is loaded with UseReputation on");
		m.Insert("Objectives", "in order (when Sequential): each has a Type and the fields that type uses");
		m.Insert("Type", "travel | collect | deliver | kill | action | craft | talk | drive | stat");
		m.Insert("Text", "objective line in the journal/HUD; empty = written automatically from the type");
		m.Insert("Classes", "kill: class names or infected / animal / player / ai; collect+deliver: item classes; action: action class names (ActionBandageSelf...); craft: recipe names or the class of the item made; drive: vehicle classes; spawn: what to spawn at Position (ZmbM_..., Animal_..., creature-mod classes; eai:<unit class> for Expansion AI soldiers when that mod is on the server), Count = how many, picked at random from the list");
		m.Insert("Targets", "action only: what the action was used on (class names), empty = anything");
		m.Insert("Weapons", "kill only: weapon classes (or parents, e.g. Rifle_Base) the kill must be made with; empty = any weapon");
		m.Insert("Count", "how many (items, kills, actions, crafts, stat growth)");
		m.Insert("Position", "travel: [x, y, z] of the place; kill: optional area centre");
		m.Insert("Radius", "metres around Position");
		m.Insert("NPC", "talk: the NPC ID to speak to");
		m.Insert("Stat", "stat: kills_infected, kills_animal, kills_player, kills_ai, deaths, distance_m, playtime_s, quests_completed, crafts, actions, fish_caught, vehicles_driven");
		m.Insert("Consume", "collect/deliver: 1 = the items are taken at the turn-in");
		m.Insert("Marker", "1 = show the position on HUD and map");
		m.Insert("Positions", "stash: possible spots [x, y, z], one is picked per player; Classes[0] = container (UndergroundStash = buried sea chest, dig it out with a shovel; or SeaChest, WoodenCrate, Barrel_Green... found by standing within Radius)");
		m.Insert("Loot", "stash: items inside (ClassName, Quantity, Fill, Attachments, Items)");
		m.Insert("Loadout", "spawn with eai: units: Expansion loadout file name (profiles/ExpansionMod/Loadouts), empty = the unit's default");
		m.Insert("Faction", "spawn with eai: units: Expansion faction name, default West (hostile to everyone)");
		m.Insert("Shared", "1 = team objective: spawn: one set per spot shared by everyone who has it active, kills credit all of them within Radius + 30 m; kill: any player's kill credits everyone within Radius + 30 m who has it active");
		m.Insert("Rewards", "items given at the turn-in: ClassName, Quantity (stack size for money/ammo, count otherwise), Fill, Attachments, Items (things inside or on it)");
		m.Insert("RewardChoices", "optional: rewards the player picks from at the turn-in (same shape as Rewards); everything in Rewards is still paid on top. Empty = no choice");
		m.Insert("RewardPicks", "how many of RewardChoices the player keeps, usually 1");
		m.Insert("StartItems", "items handed over on accept (same shape as Rewards); taken back on abandon; a deliver objective with Consume takes them at the turn-in");
		m.Insert("ClassName", "item class");
		m.Insert("Quantity", "stack size for stackables (money, ammo, rags), number of copies otherwise");
		m.Insert("Fill", "how full each copy is, in the item's own units: pills, millilitres, rounds in a magazine, battery charge; 0 or left out = as spawned (usually full), -1 = empty");
		m.Insert("Attachments", "class names fitted to the item: into a slot when it has one, else inside it (a bandage in a kit)");
		m.Insert("Items", "items inside or on this item, each with ClassName, Quantity, Fill, Attachments and Items again: a bottle of five pills in a first aid kit, a battery in the scope on a rifle. What does not fit goes to the player instead");
		m.Insert("AcceptText", "what the NPC says when the player accepts; %1 = the player's name, %NPC% = the NPC's name (also in Description, objective texts and greetings)");
		m.Insert("ProgressText", "what the NPC says while the quest is active");
		m.Insert("CompleteText", "what the NPC says at the turn-in");
		m.Insert("AcceptSound", "sound set name played on the NPC at accept (your own CfgSoundSets), empty = silent");
		m.Insert("ProgressSound", "sound set while active");
		m.Insert("CompleteSound", "sound set at the turn-in");
		m.Insert("AcceptEmote", "NPC gesture at accept: greeting, point, thumb, thumbdown, silence, taunt, timeout, heart, facepalm, watching, hold, listening, pointself, lookatme, okay, throat, clap, dab, move, down, come, kiss, elbow, think, nod, shake, shrug, salute, sos, dance, campfire, sit, sitb, kneel, lie; empty = none");
		m.Insert("ProgressEmote", "NPC gesture when the player hands in too early");
		m.Insert("CompleteEmote", "NPC gesture at the turn-in");
		return m;
	}

	static map<string, string> NPCs()
	{
		map<string, string> m = new map<string, string>;
		m.Insert("NPCs", "quest givers, spawned at server start and on Reload config");
		m.Insert("ID", "referenced by quests (GiverNPC, TurnInNPC, talk objectives)");
		m.Insert("Name", "the name under the crosshair and in the Talk prompt, in the menu header and on quest cards");
		m.Insert("ClassName", "a person: EDZ_QuestNPC (Mirek) or EDZ_QuestNPC_<Name>; the poster board: EDZ_QuestBoard; or the class of any static object (a notice board, a locker, a terminal...), which the mod places here and makes the giver. Items, creatures and vehicles are refused");
		m.Insert("Position", "[x, y, z]; y 0 = on the ground, use open ground. For a board or other object a height you write is that of the model's own origin, which for most models is their middle, not their foot");
		m.Insert("Orientation", "[yaw, pitch, roll] in degrees, yaw = facing direction");
		m.Insert("Clothing", "any wearable classes, the right slot is found automatically");
		m.Insert("InHands", "optional item held in the hands, empty for none");
		m.Insert("Greeting", "first line of the menu when a player talks to this NPC");
		m.Insert("GreetingSound", "sound set played when the menu opens, empty = silent");
		m.Insert("IdleEmotes", "random gestures while idle, e.g. \"watching\", \"timeout\", \"shrug\", \"sit\" (full list under AcceptEmote in Quests.json); empty = stands still");
		m.Insert("IdleEverySeconds", "average seconds between idle gestures");
		m.Insert("IdleHoldSeconds", "how long a held pose lasts");
		m.Insert("GreetEmote", "gesture when a player opens the menu, empty = none");
		m.Insert("FacePlayer", "1 = turn towards players within FaceDistance");
		m.Insert("FaceDistance", "metres");
		m.Insert("VehicleSpawn", "[x, y, z] where a vehicle reward is placed (open ground near the NPC), 0 0 0 = vehicles wait as pending rewards for an NPC that has a spot");
		m.Insert("VehicleSpawnOrientation", "[yaw, pitch, roll] of the parked vehicle");
		m.Insert("MapMarker", "always | never | discovered (on the map once this player has talked to the NPC, holds a quest handing in here, or completed one it gave)");
		m.Insert("Route", "waypoints [[x, y, z], ...] walked in order and looped (y 0 = ground); empty = stands still. Admin 'walk <id|near>' sends an NPC to you for a test");
		m.Insert("RouteEmotes", "one entry per Route spot, in order: the gesture held during the pause there (\"sit\", \"\", \"campfire\"); \"\" = TaskEmote, \"none\" = stand still at that spot");
		m.Insert("RouteDwell", "one entry per Route spot, in order: seconds to pause there; 0 = DwellSeconds");
		m.Insert("ZoneRadius", "metres: with no Route, wander to random spots this far from Position; 0 = off");
		m.Insert("WalkSpeed", "1 walk, 2 jog");
		m.Insert("DwellSeconds", "pause at each spot; a player opening the menu or standing within FaceDistance pauses the walk until they leave");
		m.Insert("TaskEmote", "gesture held during each pause (sit, campfire, watching...), empty = none");
		m.Insert("Prompt", "a static object as the giver: the word its F prompt starts with, followed by Name; empty = Read. A person always says Talk, the poster board Read");
		return m;
	}

	static map<string, string> Achievements()
	{
		map<string, string> m = new map<string, string>;
		m.Insert("Entries", "earned automatically when a player's stat reaches Threshold");
		m.Insert("ID", "unique key, used in RequiredAchievements and player files");
		m.Insert("Name", "shown in the Achievements tab");
		m.Insert("Description", "shown under the name");
		m.Insert("Category", "free text used to group the list");
		m.Insert("Stat", "kills_infected, kills_animal, kills_player, kills_ai, kills_total, deaths, distance_m, playtime_s, quests_completed, crafts, actions, fish_caught, vehicles_driven, achievements");
		m.Insert("Threshold", "the stat value that earns it");
		m.Insert("Classes", "kill stats only: what the kill must be, class names or parents (Animal_UrsusArctos, Animal_CanisLupus, ZmbM_...) or infected / animal / player / ai; empty = everything the Stat counts. With a list the medal counts on its own, from the day it is added");
		m.Insert("Weapons", "kill stats only: weapon classes or parents (Mosin9130, BoltActionRifle_Base, Pistol_Base) the kill must be made with; empty = any weapon");
		m.Insert("Icon", "medal texture: medal_skull, medal_boot, medal_fish, medal_wheel, medal_tools, medal_rifles, medal_compass, medal_hourglass; empty = picked from the stat");
		m.Insert("Hidden", "1 = not shown until earned");
		m.Insert("Announce", "1 = tell the server when someone earns it");
		m.Insert("Experience", "XP given when earned (EnableLevels)");
		m.Insert("Rewards", "items given when earned: ClassName, Quantity, Fill, Attachments, Items");
		m.Insert("Tiers", "optional steps, up to five (bronze, silver, gold, platinum, diamond): the medal is earned again at each one and changes colour. Each step: Threshold (the count it needs, rising), Rewards and Experience (paid at that step), Name (empty = Bronze, Silver...), Icon (own texture for that step, empty = this medal in the step's colour). With steps set, Threshold / Experience / Rewards above are not used. A quest can ask for a step: RequiredAchievements \"id#3\"");
		return m;
	}
}

// The game's JSON writer prints a float with every digit of its binary value: 15008.3 comes out as 15008.2998046875
// and 3.6 as 3.6002724170684816. In a file an owner reads, that looks like a changed number. Tidy() cuts every number
// that stands outside quotes and has more than three decimals to three (rounded), which is finer than a float holds
// at map coordinates, and drops trailing zeros: 15008.3, 9396.4, -1.637, 4.0. Text inside quotes is never touched,
// whole numbers and numbers with an exponent are left as they are.
class EDZ_QNumbers
{
	static bool IsDigit(string c)
	{
		int a = c.ToAscii();
		return a >= 48 && a <= 57;
	}

	static string Tidy(string line)
	{
		int n = line.Length();
		if (n < 6 || line.IndexOf(".") < 0)
			return line;
		string res = "";
		bool inStr = false;
		bool esc = false;
		int i = 0;
		while (i < n)
		{
			string c = line.Get(i);
			if (inStr)
			{
				res += c;
				if (esc)
					esc = false;
				else if (c == "\\")
					esc = true;
				else if (c == "\"")
					inStr = false;
				i++;
				continue;
			}
			if (c == "\"")
			{
				inStr = true;
				res += c;
				i++;
				continue;
			}
			bool startsNumber = IsDigit(c);
			if (!startsNumber && c == "-" && i + 1 < n && IsDigit(line.Get(i + 1)))
				startsNumber = true;
			if (!startsNumber)
			{
				res += c;
				i++;
				continue;
			}
			// one number token: [-]digits[.digits][e or E, sign, digits]
			int j = i;
			if (c == "-")
				j++;
			while (j < n && IsDigit(line.Get(j)))
				j++;
			int dot = -1;
			if (j < n && line.Get(j) == "." && j + 1 < n && IsDigit(line.Get(j + 1)))
			{
				dot = j;
				j++;
				while (j < n && IsDigit(line.Get(j)))
					j++;
			}
			bool expo = false;
			if (j < n && (line.Get(j) == "e" || line.Get(j) == "E"))
			{
				expo = true;
				j++;
				if (j < n && (line.Get(j) == "+" || line.Get(j) == "-"))
					j++;
				while (j < n && IsDigit(line.Get(j)))
					j++;
			}
			string token = line.Substring(i, j - i);
			if (dot < 0 || expo || j - dot - 1 <= 3)
			{
				res += token;
				i = j;
				continue;
			}
			bool neg = (c == "-");
			int wholeFrom = i;
			if (neg)
				wholeFrom = i + 1;
			string wholeStr = line.Substring(wholeFrom, dot - wholeFrom);
			if (wholeStr.Length() > 9)
			{
				// too long for whole-number arithmetic: leave it exactly as the writer gave it
				res += token;
				i = j;
				continue;
			}
			int whole = wholeStr.ToInt();
			int frac = line.Substring(dot + 1, 3).ToInt();
			if (line.Get(dot + 4).ToAscii() >= 53)
				frac++;
			if (frac >= 1000)
			{
				frac = 0;
				whole++;
			}
			string fracStr = frac.ToString();
			while (fracStr.Length() < 3)
				fracStr = "0" + fracStr;
			while (fracStr.Length() > 1 && fracStr.Get(fracStr.Length() - 1) == "0")
				fracStr = fracStr.Substring(0, fracStr.Length() - 1);
			string tidy = whole.ToString() + "." + fracStr;
			if (neg && (whole != 0 || frac != 0))
				tidy = "-" + tidy;
			res += tidy;
			i = j;
		}
		return res;
	}
}

// Config files written by an older version of the mod: how they are told apart and kept before they are rewritten.
class EDZ_QFiles
{
	// field names a file of the current layout mentions (as "Name":). A file that lacks one was written by an older
	// version, or by hand without it. Add the newest field of a file here when a version adds one.
	static TStringArray SettingsMarks()
	{
		TStringArray a = {"\"AutoUpdateFiles\":"};
		return a;
	}

	static TStringArray QuestMarks()
	{
		TStringArray a = {"\"RequiredAchievements\":", "\"RewardChoices\":", "\"RequiredHardlineReputation\":"};
		return a;
	}

	static TStringArray NpcMarks()
	{
		TStringArray a = {"\"Prompt\":"};
		return a;
	}

	static TStringArray AchievementMarks()
	{
		TStringArray a = {"\"Weapons\":", "\"Tiers\":"};
		return a;
	}

	// the whole file as text, comments and all; "" when it cannot be opened
	static string ReadText(string path)
	{
		FileHandle fh = OpenFile(path, FileMode.READ);
		if (!fh)
			return "";
		string text = "";
		string line;
		while (FGets(fh, line) >= 0)
			text += line + "\n";
		CloseFile(fh);
		return text;
	}

	// true when the file's text mentions every mark
	static bool Mentions(string path, TStringArray marks)
	{
		string text = ReadText(path);
		foreach (string m : marks)
		{
			if (!text.Contains(m))
				return false;
		}
		return true;
	}

	// the folder the files of before this version's rewrite are kept in
	static string BackupDir()
	{
		return EDZ_QConst.DIR_BACKUP + "/before-" + EDZ_QConst.VERSION;
	}

	// copies a config file there under its own name (rel = "Settings.json", "Quests/x.json"), once: a copy that is
	// already there is the file as the owner had it and is never overwritten. True when a copy exists afterwards.
	static bool Keep(string path, string rel)
	{
		MakeDirectory(EDZ_QConst.DIR_BACKUP);
		MakeDirectory(BackupDir());
		if (rel.IndexOf("Quests/") == 0)
			MakeDirectory(BackupDir() + "/Quests");
		string dst = BackupDir() + "/" + rel;
		if (FileExist(dst))
			return true;
		CopyFile(path, dst);
		return FileExist(dst);
	}
}

class EDZ_QUtil
{
	// a label cut to max characters with a trailing "..." (HUD lines, map markers)
	static string Short(string s, int max)
	{
		if (s.Length() <= max)
			return s;
		if (max < 4)
			max = 4;
		string cut = s.Substring(0, max - 3);
		cut.TrimInPlace();
		return cut + "...";
	}

	static string Today()
	{
		int y, m, d;
		GetYearMonthDay(y, m, d);
		string ms = m.ToString();
		if (m < 10)
			ms = "0" + ms;
		string ds = d.ToString();
		if (d < 10)
			ds = "0" + ds;
		return y.ToString() + "-" + ms + "-" + ds;
	}

	// days since 2000-01-01 (UTC); good enough for daily/weekly keys and cooldowns
	static int DayNumber()
	{
		int y, m, d;
		GetYearMonthDayUTC(y, m, d);
		int a = (14 - m) / 12;
		int yy = y + 4800 - a;
		int mm = m + 12 * a - 3;
		int jdn = d + (153 * mm + 2) / 5 + 365 * yy + yy / 4 - yy / 100 + yy / 400 - 32045;
		return jdn - 2451545;
	}

	// seconds since 2000-01-01 (UTC)
	static int NowSeconds()
	{
		int h, mi, s;
		GetHourMinuteSecondUTC(h, mi, s);
		return DayNumber() * 86400 + h * 3600 + mi * 60 + s;
	}

	static int WeekNumber()
	{
		return (DayNumber() + 5) / 7;   // 2000-01-01 was a Saturday; +5 makes weeks start on Monday
	}

	static string DisplayName(string className)
	{
		string dn;
		if (GetGame().ConfigIsExisting("CfgVehicles " + className))
			GetGame().ConfigGetText("CfgVehicles " + className + " displayName", dn);
		else if (GetGame().ConfigIsExisting("CfgWeapons " + className))
			GetGame().ConfigGetText("CfgWeapons " + className + " displayName", dn);
		else if (GetGame().ConfigIsExisting("CfgMagazines " + className))
			GetGame().ConfigGetText("CfgMagazines " + className + " displayName", dn);
		if (dn == "")
			return className;
		return dn;
	}

	static string ItemSummary(array<ref EDZ_QItem> items)
	{
		string s;
		for (int i = 0; i < items.Count(); i++)
		{
			if (i > 0)
				s += ", ";
			s += items[i].Quantity.ToString() + "x " + DisplayName(items[i].ClassName);
		}
		if (s == "")
			s = "nothing";
		return s;
	}

	// double quotes (34) become apostrophes, backslashes (92) and control characters are dropped
	static string JsonEscape(string s)
	{
		string result = "";
		for (int i = 0; i < s.Length(); i++)
		{
			string c = s.Get(i);
			int code = c.ToAscii();
			if (code == 92 || code < 32)
				continue;
			if (code == 34)
				result += "'";
			else
				result += c;
		}
		return result;
	}

	// string.ToLower()/ToUpper() modify the string they are called on and return a count; these return a changed COPY
	static string Lower(string s)
	{
		s.ToLower();
		return s;
	}

	static string Upper(string s)
	{
		s.ToUpper();
		return s;
	}

	static string Meters(float m)
	{
		if (m >= 1000)
			return (Math.Round(m / 100) / 10).ToString() + " km";
		return Math.Round(m).ToString() + " m";
	}

	// "1 h 05 min", "12 min", "45 s"
	static string Duration(int seconds)
	{
		if (seconds < 0)
			seconds = 0;
		if (seconds < 60)
			return seconds.ToString() + " s";
		int mins = seconds / 60;
		if (mins < 60)
			return mins.ToString() + " min";
		int h = mins / 60;
		int rm = mins % 60;
		string rms = rm.ToString();
		if (rm < 10)
			rms = "0" + rms;
		if (h < 48)
			return h.ToString() + " h " + rms + " min";
		return (h / 24).ToString() + " d " + (h % 24).ToString() + " h";
	}

	static bool ListHas(TStringArray list, string value)
	{
		string lv = Lower(value);
		foreach (string s : list)
		{
			if (Lower(s) == lv)
				return true;
		}
		return false;
	}
}
