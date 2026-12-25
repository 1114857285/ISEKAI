function Assert-IsekaiLaunchAvailable {
    param([Parameter(Mandatory)][string]$Executable,[switch]$AnyGame)

    # Check the full image path. Separate map checkouts also run an ISEKAI.exe;
    # the save-isolated human arena must neither attach to one nor treat it as ours.
    $running = @(Get-Process -Name ISEKAI,Codes -ErrorAction SilentlyContinue |
        Where-Object { $AnyGame -or $_.Path -eq $Executable })
    if ($running.Count) {
        $identities = @($running | ForEach-Object {
            if ($_.Path) { "PID $($_.Id): $($_.Path)" } else { "PID $($_.Id) (path not available)" }
        }) -join '; '
        throw "Another game is running: $identities. Requested: $Executable. Nothing was closed or attached."
    }
}

function Clear-IsekaiLaunchOverrides {
    param([Parameter(Mandatory)][ValidateSet('Ordinary','Observation')][string]$Mode)

    # Only the explicit player preferences below follow the ordinary launch.
    # Commands for previews, SDK hosts and experiments have separate entry points.
    $playerPreferences = @()
    if ($Mode -eq 'Ordinary') {
        $playerPreferences = @(
            'DX12_INPUT_BINDINGS_PATH', 'DX12_GAME_UI_LANGUAGE',
            'DX12_WINDOW_WIDTH', 'DX12_WINDOW_HEIGHT', 'DX12_BORDERLESS_FULLSCREEN',
            'DX12_ISEKAI_SESSION_SAVE', 'DX12_ISEKAI_SESSION_SAVE_PATH'
        )
    }
    # Isolate same-game raster A/B without enabling any map, save, AI or combat
    # diagnostic. Only literal booleans may cross either launcher boundary.
      $renderComparison = @('DX12_DEFERRED_TERRAIN', 'DX12_SHADOW_CASTER_CULLING', 'DX12_FRAME_PIPELINING',
          'DX12_ISEKAI_STATIC_GPU_INSTANCE_DISABLE')
    if ($Mode -eq 'Observation') {
        $playerPreferences += 'DX12_DLSS_SETTINGS_PATH'
        $renderComparison += @(
            'DX12_ISEKAI_MAIN_VIEW_VISIBILITY',
            'DX12_ISEKAI_LEGION_POSE_CACHE', 'DX12_FRAME_PIPELINING_TRACE',
            'DX12_ISEKAI_LEGION_CPU_STAGES', 'DX12_ISEKAI_LEGION_SIM_DETAIL', 'DX12_ISEKAI_LEGION_COMPARISON_CAMERA', 'DX12_ISEKAI_LEGION_SHADOW_VIEW_REUSE',
            'DX12_ISEKAI_LEGION_ASSEMBLY_TRACE', 'DX12_ISEKAI_LEGION_GPU_PART_PACK',
            'DX12_ISEKAI_LEGION_PART_PACK_INTERLEAVE', 'DX12_ISEKAI_CUBERIG_CLIP_KEY_REUSE',
            'DX12_ISEKAI_CUBERIG_BLEND_REUSE', 'DX12_CUBE_RIG_V2_EQUIVALENCE_AUDIT',
            'DX12_ISEKAI_SQUAD_THREAT_SNAPSHOT', 'DX12_ISEKAI_SQUAD_THREAT_VALIDATE',
            'DX12_ISEKAI_SQUAD_THREAT_PROFILE', 'DX12_ISEKAI_CROWD_SUBBLOCKS', 'DX12_BATTLEFIELD_CROWD_AUDIT'
        )
    }
    foreach ($entry in (Get-ChildItem Env: | Where-Object Name -Like 'DX12_*')) {
        if ($entry.Name -notin $playerPreferences -and
            !($entry.Name -in $renderComparison -and $entry.Value -in @('0','1'))) {
            [Environment]::SetEnvironmentVariable($entry.Name,[NullString]::Value,'Process')
        }
    }
}

function Set-IsekaiSiegeArenaPreference {
    param([Parameter(Mandatory)][ValidateSet('castle','city')][string]$Map)
    # These are the ordinary arena's startup preferences, not a match order.
    $env:DX12_ISEKAI_SIEGE_TEST_MAP = $Map.ToLowerInvariant()
    $env:DX12_ISEKAI_SKIP_ORIGIN_SELECTION = '1'
    $env:DX12_ISEKAI_SCENE_PREVIEW = 'siege-arena'
}
