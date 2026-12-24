# Maps

Map files are downloaded, not committed. Run `scripts/fetch-map`.

## mars-vm-128.i16

Valles Marineris and surroundings: 24°S-8°N, 270-330°E, 128 pixels/degree.
4096 rows of 7680 little-endian int16 metres, north to south, west to east.
Heights are relative to the MOLA areoid. The script checks SHA-256 sums of both
the downloaded rows and the finished crop.

**Source:** Mars Global Surveyor MOLA Mission Experiment Gridded Data Record
(MEGDR), data set `MGS-M-MOLA-5-MEGDR-L3-V1.0`, products `MEGT44N270HB` and
`MEGT00N270HB`, from the
[PDS Geosciences Node](https://pds-geosciences.wustl.edu/missions/mgs/megdr.html).

**Credit:** NASA / JPL / GSFC, MOLA Science Team (D. E. Smith et al., 2003).
PDS archives are public; please cite the data set when publishing work made
with it.

**Known limits:** many pixels are interpolated between orbit tracks, and gaps
of up to 12 km occur near the equator. The two source tiles meet at the equator,
where the step between rows averages 31 m rather than about 17 m for its
neighbours. The tiles are aligned; the step is in the source data.
