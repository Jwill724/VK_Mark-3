#pragma once

#include <unordered_map>
#include <memory>

class Scene;
class FrameContext;
class Profiler;
class BindlessImageTable;
struct ModelAsset;
struct GLFWwindow;
struct InstanceState;
struct Extents2D;

enum class ModelID // TODO: This goes somewhere else, not here
{
	Sponza,
	SponzaIntelMain,
	SponzaIntelCurtains,
	SponzaIntelIvy,
	SponzaIntelTree,
	SanMiguel,
	Bistro,
	BistroExt,
	MRSpheres,
	Duck,
	DamagedHelmet,
	DragonAttenuation, // Transmission
	DragonDispersion,
	City,
	Structure,
	WrathDragon,
	Mech,
	YellowMech,
	YellowMech4k,
	Mini,

	Backrooms,
	Market,
	Classroom,
	MountWario,
	BangkokRush,

	DeNuke,
	Spiderman,
	Ironman,
	SpaceShipHall,
	Warehouse,
	StarwarsHallway,

	ClearcoatTest,
	IridesceneSuzanne,
	TransmissionRoughTest,

	CompareSheen,

	Count
};

namespace World
{
	Scene& GetScene(); // Scary global reference
	InstanceState& GetInstanceState();

	inline std::unordered_map<ModelID, std::shared_ptr<ModelAsset>> _loadedScenes;

	void OnSceneLoaded(std::shared_ptr<ModelAsset> asset);

	void Init(
		const BindlessImageTable& renderer,
		Extents2D renderExtent,
		Extents2D displayExtent,
		Profiler& profiler,
		GLFWwindow* window);
	void Cleanup();

	void UpdateWorldState(
		uint32_t frameNumber,
		const Extents2D& renderExtent,
		const Extents2D& displayExtent,
		FrameContext& frameCtx,
		Profiler& profiler,
		GLFWwindow* window,
		const float adaptedEV100,
		bool isTemporalAllowed);
}
