"""Shared ownership bounds for the R4 native weather mixer."""
def check_audio_voices(audio, allow_stopped=False):
    stopped = allow_stopped and audio['sample_frames'] == 0
    expected = (0, 0, 0) if stopped else (9, 5, 4)
    assert (audio['voices'], audio['bed_voices'], audio['local_voices']) == expected, 'weather voice ownership changed'
    assert audio['max_voices'] == 9, 'weather voice cap changed'
