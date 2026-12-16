"""Create a recognition update ZIP from two verified complete resource manifests."""
import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent/'python'))
from gamesub import resource_updates
from gamesub.prepare_resources import file_spec


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--base', type=Path, required=True)
    p.add_argument('--target', type=Path, required=True)
    p.add_argument('--resource', required=True)
    p.add_argument('--output', type=Path, required=True)
    a = p.parse_args()
    try:
        plan = resource_updates.build(a.base.absolute(), a.target.absolute(), a.output, a.resource)
        print(json.dumps(dict(resource=plan['resource'], base=plan['base'], target=plan['target'],
                              filename=a.output.name, **file_spec(a.output)), indent=2))
    except resource_updates.ERRORS as exc:
        p.exit(1, f'Recognition update: {exc}\n')


if __name__ == '__main__':
    main()
