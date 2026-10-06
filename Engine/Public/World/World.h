#pragma once

#include "Core/DataStructures/Stack.h"

namespace Turbo
{
	class FCamera;
	struct FMesh;
	struct Texture;
	struct Engine;

	struct FSpawnedByLevelTag {};

	struct World
	{
   	TStaticStack<THandle<FMesh>, 1024> mLoadedMeshes;
   	TStaticStack<THandle<Texture>, 1024> mLoadedTextures;

	   /* Properties */
   	entt::registry mRegistry;

      /* Level loading */
      void Init(Engine* engine);
		void OpenLevel(Engine* engine, FName path);
		void UnloadLevel();
	};
} // Turbo
