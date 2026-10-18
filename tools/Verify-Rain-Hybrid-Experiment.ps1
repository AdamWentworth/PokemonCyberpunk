[CmdletBinding()]
param(
    [ValidateSet('switches','views','contacts','startup','rock','haze','source-controls')][string]$Stage='views',
    [ValidateSet('vulkan','d3d12')][string]$OnlyRenderer,
    [string]$OutputRoot='artifacts/rain-hybrid-experiment'
)
$ErrorActionPreference='Stop'
$projectRoot=Split-Path $PSScriptRoot -Parent
Push-Location $projectRoot
$previous=@{}
foreach($name in @('PHLOSION_RAIN_INTENSITY','PHLOSION_WEATHER_AUDIO_STYLE','PHLOSION_RAIN_REVIEW_LAYER','PHLOSION_DISABLE_HYBRID_DISTANT_HAZE')) {
    $previous[$name]=[Environment]::GetEnvironmentVariable($name,'Process')
}
try {
    $apis=if($OnlyRenderer){@($OnlyRenderer)}else{@(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))}
    if($Stage -eq 'switches') {
        foreach($api in $apis) {
            & "$PSScriptRoot/Launch-Editor.ps1" -SkipBuild -Probe -ProbeRainComparisons -Renderer $api -ProbeOutputRoot "$OutputRoot/switches"
        }
    } elseif($Stage -eq 'views') {
        $env:PHLOSION_WEATHER_AUDIO_STYLE='cp2077'
        foreach($strength in @('0.5','1')) {
            $env:PHLOSION_RAIN_INTENSITY=$strength
            foreach($api in $apis) {
                & "$PSScriptRoot/Verify-SkyWeather.ps1" -OnlyAspect 16x9 -OnlyPreset night -WorldHour 22 -OnlyRenderer $api `
                    -OutskirtStation -WeatherPreset overcast -RainPreset cycle -RainStyle hybrid-experiment `
                    -WetnessReviewSeconds 45 -CaptureFrame 90 -CaptureWeatherAudio -OutputRoot "$OutputRoot/views-$strength"
            }
        }
    } elseif($Stage -eq 'contacts') {
        $fixtureRoot=Join-Path $OutputRoot 'contact-views'
        New-Item -ItemType Directory -Force -Path $fixtureRoot | Out-Null
        foreach($view in @('puddle','hard')) {
            $scene=Get-Content -LiteralPath '.phlosion/outskirt-station/v1/encounter.json' -Raw | ConvertFrom-Json
            $scene.wes_spawn=if($view -eq 'puddle'){@(-6,0.9,7.5)}else{@(-4,0.9,-19)}
            $scene.camera.pivot_offset=if($view -eq 'puddle'){@(0,-0.5,-2.5)}else{@(0,4,-2.5)}
            $scene.camera.distance=2.2
            $scene.camera.pitch_radians=0.8
            $scene | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath (Join-Path $fixtureRoot "$view.json") -Encoding UTF8
        }
        $env:PHLOSION_WEATHER_AUDIO_STYLE='cp2077'
        $env:PHLOSION_RAIN_INTENSITY='1'
        $env:PHLOSION_RAIN_REVIEW_LAYER='impacts'
        foreach($api in $apis) { foreach($view in @('puddle','hard')) {
            & "$PSScriptRoot/Verify-SkyWeather.ps1" -OnlyAspect 16x9 -OnlyPreset night -WorldHour 22 -OnlyRenderer $api -OnlyHost runtime `
                -OutskirtStation -BlockoutEncounter "$OutputRoot/contact-views/$view.json" -WeatherPreset overcast -RainPreset cycle -RainStyle hybrid-experiment `
                -WetnessReviewSeconds 45 -CameraPitch 0.8 -CaptureFrame 90 -OutputRoot "$OutputRoot/contacts/$view"
        } }
    } elseif($Stage -eq 'rock') {
        $fixtureRoot=Join-Path $OutputRoot 'contact-views'
        New-Item -ItemType Directory -Force -Path $fixtureRoot | Out-Null
        $scene=Get-Content -LiteralPath '.phlosion/outskirt-station/v1/encounter.json' -Raw | ConvertFrom-Json
        $rock=$scene.collision.boxes | Where-Object name -eq 'Desert rock | cluster 01 piece 01' | Select-Object -First 1
        if (!$rock) {throw 'Rock contact fixture requires the exported rock collider'}
        $scene.wes_spawn=@($rock.center[0],0.9,($rock.center[2]+2.5))
        $scene.camera.pivot_offset=@(0,($rock.center[1]+$rock.half_extents[1]+0.75-0.9),-2.5)
        $scene.camera.distance=3.5
        $scene.camera.pitch_radians=1.0
        $scene | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath (Join-Path $fixtureRoot 'rock.json') -Encoding UTF8
        $env:PHLOSION_WEATHER_AUDIO_STYLE='cp2077'
        $env:PHLOSION_RAIN_INTENSITY='1'
        $env:PHLOSION_RAIN_REVIEW_LAYER='impacts'
        foreach($api in $apis) {
            & "$PSScriptRoot/Verify-SkyWeather.ps1" -OnlyAspect 16x9 -OnlyPreset night -WorldHour 22 -OnlyRenderer $api -OnlyHost runtime `
                -OutskirtStation -BlockoutEncounter "$OutputRoot/contact-views/rock.json" -WeatherPreset overcast -RainPreset cycle -RainStyle hybrid-experiment `
                -WetnessReviewSeconds 45 -CameraPitch 1.0 -CaptureFrame 120 -OutputRoot "$OutputRoot/contacts/rock"
        }
    } elseif($Stage -eq 'haze') {
        $env:PHLOSION_WEATHER_AUDIO_STYLE='cp2077'
        $env:PHLOSION_RAIN_INTENSITY='1'
        $env:PHLOSION_DISABLE_HYBRID_DISTANT_HAZE='1'
        foreach($api in $apis) {
            & "$PSScriptRoot/Verify-SkyWeather.ps1" -OnlyAspect 16x9 -OnlyPreset night -WorldHour 22 -OnlyRenderer $api -OnlyHost runtime `
                -OutskirtStation -WeatherPreset overcast -RainPreset cycle -RainStyle hybrid-experiment `
                -WetnessReviewSeconds 45 -CaptureFrame 90 -OutputRoot "$OutputRoot/haze-off"
        }
    } elseif($Stage -eq 'source-controls') {
        $env:PHLOSION_RAIN_INTENSITY='1'
        foreach($style in @('cp2077-v4','current')) {
            $env:PHLOSION_WEATHER_AUDIO_STYLE=if($style -eq 'current'){'current'}else{'cp2077'}
            foreach($api in $apis) {
                & "$PSScriptRoot/Verify-SkyWeather.ps1" -OnlyAspect 16x9 -OnlyPreset night -WorldHour 22 -OnlyRenderer $api `
                    -OutskirtStation -WeatherPreset overcast -RainPreset cycle -RainStyle $style `
                    -WetnessReviewSeconds 45 -CaptureFrame 90 -OutputRoot "$OutputRoot/source-controls/$style"
            }
        }
    } else {
        $env:PHLOSION_WEATHER_AUDIO_STYLE='cp2077'
        $env:PHLOSION_RAIN_INTENSITY='1'
        $env:PHLOSION_RAIN_REVIEW_LAYER='streaks'
        foreach($api in $apis) { foreach($style in @('cp2077-v4','hybrid-experiment')) {
            foreach($frame in @(5,43,90,429,510)) {
                & "$PSScriptRoot/Verify-SkyWeather.ps1" -OnlyAspect 16x9 -OnlyPreset night -WorldHour 22 -OnlyRenderer $api -OnlyHost runtime `
                    -OutskirtStation -WeatherPreset overcast -RainPreset cycle -RainStyle $style `
                    -CaptureFrame $frame -OutputRoot "$OutputRoot/startup/$style/frame-$frame"
            }
        } }
    }
} finally {
    foreach($name in $previous.Keys) { [Environment]::SetEnvironmentVariable($name,$previous[$name],'Process') }
    Pop-Location
}
